<#
.SYNOPSIS
  Copy engine\files\ over a Chromium checkout and apply engine\patches\series in order.

.DESCRIPTION
  Idempotent: re-running on an already patched tree changes nothing. For every patch in the series
    1. git apply --check              -> clean on this tree, apply it
    2. git apply --check --reverse    -> already applied, skip
    3. git apply --3way               -> fuzzy; succeeds only without conflicts, otherwise STOP
  The first patch that fails stops the script with exit code 1 and a message that says what to do.
  New files (engine\files\**) are copied with the same relative path into the tree on every run.

  -Src       root of the Chromium checkout (the directory with BUILD.gn and chrome\VERSION), must be a git repo
  -EngineDir engine directory (default: parent of this script's directory)
  -Reset     before doing anything: git reset --hard && remove the files that engine\files adds (clean re-apply)

  Line endings (review 3): a clone / actions/checkout of the ENGINE repo on Windows with core.autocrlf=true (Git for Windows
  default; the hosted runner images do not override it) turns patches\*.patch and files\** into CRLF. A CRLF patch never applies
  to the LF Chromium tree ("patch does not apply", also with --3way; reproduced). This script therefore applies every patch from
  an LF-normalised temporary copy and copies text files from files\ with LF endings. LF input is used as is (no temp copy).

  Windows PowerShell 5.1 and PowerShell 7 compatible.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Src,
    [string]$EngineDir = '',
    [switch]$Reset
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

# NOT in the param() default: under `powershell.exe -File` (Windows PowerShell 5.1) $PSScriptRoot is empty while the
# param defaults are evaluated ("Cannot bind argument to parameter 'Path' because it is an empty string").
if (-not $EngineDir) { $EngineDir = Split-Path -Parent $PSScriptRoot }

# ISO-8859-1: one byte <-> one char, so any file content survives a string round trip unchanged.
$script:Latin1 = [System.Text.Encoding]::GetEncoding(28591)
$script:LfTemp = $null
$script:LfPatches = 0
$script:LfFiles = 0

function ConvertTo-LfText {
    # $null when the bytes contain no CRLF pair, otherwise the content as a string with every CRLF replaced by LF.
    param([byte[]]$Bytes)
    $s = $script:Latin1.GetString($Bytes)
    if ($s.IndexOf("`r`n") -lt 0) { return $null }
    return $s.Replace("`r`n", "`n")
}

function Get-LfPatchPath {
    # The patch itself when it has LF endings, else the path of an LF copy in a temp directory.
    param([string]$Path)
    $text = ConvertTo-LfText ([System.IO.File]::ReadAllBytes($Path))
    if ($null -eq $text) { return $Path }
    if (-not $script:LfTemp) {
        $script:LfTemp = Join-Path ([System.IO.Path]::GetTempPath()) ('bb-patches-' + [Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $script:LfTemp -Force | Out-Null
    }
    $dst = Join-Path $script:LfTemp ([System.IO.Path]::GetFileName($Path))
    [System.IO.File]::WriteAllBytes($dst, $script:Latin1.GetBytes($text))
    $script:LfPatches++
    return $dst
}

function Remove-LfTemp {
    if ($script:LfTemp -and (Test-Path -LiteralPath $script:LfTemp)) {
        Remove-Item -LiteralPath $script:LfTemp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

function Invoke-Git {
    # Returns a hashtable: Code, Output (string). Never throws on a non-zero exit code.
    param([string[]]$GitArgs)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & git -C $script:Src -c core.autocrlf=false -c core.safecrlf=false @GitArgs 2>&1
        $code = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $prev
    }
    $text = ($out | ForEach-Object { $_.ToString() }) -join "`n"
    return @{ Code = $code; Output = $text }
}

function Stop-Patching([string]$Message) {
    Remove-LfTemp
    Write-Host ''
    Write-Host '*** apply-patches FAILED ***' -ForegroundColor Red
    Write-Host $Message -ForegroundColor Red
    exit 1
}

# ---- validate inputs --------------------------------------------------------------------------
$Src = (Resolve-Path -LiteralPath $Src).Path
$EngineDir = (Resolve-Path -LiteralPath $EngineDir).Path
if (-not (Test-Path -LiteralPath (Join-Path $Src 'BUILD.gn')) -or -not (Test-Path -LiteralPath (Join-Path $Src 'chrome\VERSION'))) {
    Stop-Patching "'$Src' does not look like a Chromium checkout (BUILD.gn or chrome\VERSION missing)."
}
if (-not (Test-Path -LiteralPath (Join-Path $Src '.git'))) {
    Stop-Patching "'$Src' is not a git checkout (.git missing); patches need git apply --3way."
}
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Stop-Patching 'git.exe not found on PATH.' }

$filesDir = Join-Path $EngineDir 'files'
$patchDir = Join-Path $EngineDir 'patches'
$seriesFile = Join-Path $patchDir 'series'
if (-not (Test-Path -LiteralPath $seriesFile)) { Stop-Patching "Series file not found: $seriesFile" }

$series = @(Get-Content -LiteralPath $seriesFile | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' -and -not $_.StartsWith('#') })
foreach ($name in $series) {
    if (-not (Test-Path -LiteralPath (Join-Path $patchDir $name))) { Stop-Patching "Patch listed in series but missing on disk: $name" }
}

$autocrlf = $null
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try { $autocrlf = (& git -C $Src config --get core.autocrlf 2>$null) } finally { $ErrorActionPreference = $prevEap }
if ($autocrlf -and $autocrlf.ToString().Trim() -eq 'true') {
    Write-Host "WARNING: core.autocrlf=true in this checkout; files may have CRLF line endings and patches will not apply. Set it to false BEFORE cloning (docs\BUILD.md)." -ForegroundColor Yellow
}

$versionLines = Get-Content -LiteralPath (Join-Path $Src 'chrome\VERSION')
Write-Host ("Chromium tree : {0}  ({1})" -f $Src, (($versionLines | Where-Object { $_ -match '=' }) -join ' '))
Write-Host ("Engine dir    : {0}" -f $EngineDir)
Write-Host ("Patches       : {0}" -f $series.Count)

# ---- optional reset -----------------------------------------------------------------------------
$newFiles = @()
if (Test-Path -LiteralPath $filesDir) {
    $newFiles = @(Get-ChildItem -LiteralPath $filesDir -Recurse -File)
}
if ($Reset) {
    Write-Host 'Reset requested: git reset --hard and removing engine files...'
    $r = Invoke-Git @('reset', '--hard', '--quiet')
    if ($r.Code -ne 0) { Stop-Patching ("git reset --hard failed:`n" + $r.Output) }
    foreach ($f in $newFiles) {
        $rel = $f.FullName.Substring($filesDir.Length).TrimStart('\', '/')
        $dst = Join-Path $Src $rel
        if (Test-Path -LiteralPath $dst) { Remove-Item -LiteralPath $dst -Force }
    }
}

# ---- 1. copy new files ---------------------------------------------------------------------------
$copied = 0
$textExt = @('.cc', '.h', '.hh', '.cpp', '.mm', '.gn', '.gni', '.py', '.mojom', '.proto', '.txt', '.md', '.json')
foreach ($f in $newFiles) {
    $rel = $f.FullName.Substring($filesDir.Length).TrimStart('\', '/')
    $dst = Join-Path $Src $rel
    $dstDir = Split-Path -Parent $dst
    if (-not (Test-Path -LiteralPath $dstDir)) { New-Item -ItemType Directory -Path $dstDir -Force | Out-Null }
    $written = $false
    if ($textExt -contains $f.Extension.ToLowerInvariant()) {
        $text = ConvertTo-LfText ([System.IO.File]::ReadAllBytes($f.FullName))
        if ($null -ne $text) {
            [System.IO.File]::WriteAllBytes($dst, $script:Latin1.GetBytes($text))
            $script:LfFiles++
            $written = $true
        }
    }
    if (-not $written) { Copy-Item -LiteralPath $f.FullName -Destination $dst -Force }
    $copied++
}
Write-Host ("Copied {0} new file(s) from files\ into the tree." -f $copied)

# ---- 2. apply the series -------------------------------------------------------------------------
$applied = 0
$skipped = 0
$threeWay = @()
foreach ($name in $series) {
    $patch = Get-LfPatchPath (Join-Path $patchDir $name)
    $fwd = Invoke-Git @('apply', '--check', '--whitespace=nowarn', $patch)
    if ($fwd.Code -eq 0) {
        $a = Invoke-Git @('apply', '--whitespace=nowarn', $patch)
        if ($a.Code -ne 0) { Stop-Patching ("git apply failed for $name even though --check passed:`n" + $a.Output) }
        Write-Host ("  [applied ] {0}" -f $name)
        $applied++
        continue
    }
    $rev = Invoke-Git @('apply', '--check', '--reverse', '--whitespace=nowarn', $patch)
    if ($rev.Code -eq 0) {
        Write-Host ("  [already ] {0}" -f $name)
        $skipped++
        continue
    }
    $m = Invoke-Git @('apply', '--3way', '--whitespace=nowarn', $patch)
    if ($m.Code -eq 0) {
        Write-Host ("  [3-way   ] {0}  (applied with a 3-way merge: REVIEW it and regenerate the patch, see docs\REBASE.md)" -f $name) -ForegroundColor Yellow
        $threeWay += $name
        $applied++
        continue
    }
    $conflicts = Invoke-Git @('diff', '--name-only', '--diff-filter=U')
    $msg = @()
    $msg += "Patch does not apply: $name"
    $msg += ''
    $msg += 'git apply --check said:'
    $msg += $fwd.Output
    $msg += ''
    $msg += 'git apply --3way said:'
    $msg += $m.Output
    if ($conflicts.Output.Trim() -ne '') {
        $msg += ''
        $msg += 'Files with conflict markers (search for <<<<<<<, and keep every BB-BEGIN / BB-END pair):'
        $msg += $conflicts.Output
    }
    $msg += ''
    $msg += "Already applied before this one: $applied patch(es), skipped: $skipped."
    $msg += "To start over: git -C `"$Src`" reset --hard   (discards ALL local changes), then re-run this script."
    $msg += 'Procedure for resolving: docs\REBASE.md'
    Stop-Patching ($msg -join "`n")
}

# ---- 3. sanity: BB-BEGIN / BB-END must balance in every touched file -----------------------------
$touched = @()
$d = Invoke-Git @('diff', '--name-only', 'HEAD')
if ($d.Code -eq 0 -and $d.Output.Trim() -ne '') { $touched += ($d.Output -split "`n") }
foreach ($f in $newFiles) { $touched += $f.FullName.Substring($filesDir.Length).TrimStart('\', '/').Replace('\', '/') }
$unbalanced = @()
foreach ($rel in ($touched | Where-Object { $_ -and $_.Trim() -ne '' } | Sort-Object -Unique)) {
    $p = Join-Path $Src ($rel.Trim() -replace '/', '\')
    if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { continue }
    $text = [System.IO.File]::ReadAllText($p)
    $b = ([regex]::Matches($text, 'BB-BEGIN')).Count
    $e = ([regex]::Matches($text, 'BB-END')).Count
    if ($b -ne $e) { $unbalanced += ("{0}  (BB-BEGIN={1}, BB-END={2})" -f $rel, $b, $e) }
}
if ($unbalanced.Count -gt 0) {
    Stop-Patching ("BB-BEGIN/BB-END markers are unbalanced after applying the series:`n" + ($unbalanced -join "`n"))
}

# provenance marker inside the git dir (not an untracked file in the tree). In a git worktree <Src>\.git is a FILE,
# so ask git for the real directory; a failure here must never fail the (already successful) patching.
try {
    $gd = Invoke-Git @('rev-parse', '--absolute-git-dir')
    if ($gd.Code -eq 0 -and $gd.Output.Trim() -ne '' -and (Test-Path -LiteralPath $gd.Output.Trim() -PathType Container)) {
        $marker = Join-Path $gd.Output.Trim() 'bb-applied.txt'
        $lines = @("applied at " + (Get-Date).ToString('s'), "series:")
        foreach ($name in $series) {
            $h = (Get-FileHash -LiteralPath (Join-Path $patchDir $name) -Algorithm SHA256).Hash
            $lines += ("  {0}  {1}" -f $h, $name)
        }
        [System.IO.File]::WriteAllText($marker, (($lines -join "`n") + "`n"))
    }
}
catch { Write-Host ("note: provenance marker not written: " + $_.Exception.Message) -ForegroundColor Yellow }

Remove-LfTemp
if ($script:LfPatches -gt 0 -or $script:LfFiles -gt 0) {
    $crlfNote = ("note: {0} patch file(s) and {1} new file(s) of the engine repo had CRLF line endings (core.autocrlf=true when it was checked out); " -f $script:LfPatches, $script:LfFiles)
    $crlfNote += 'they were applied / copied with LF endings. Set core.autocrlf=false or add a .gitattributes (docs\BUILD.md section 7.1) to avoid the conversion.'
    Write-Host $crlfNote -ForegroundColor Yellow
}
Write-Host ''
Write-Host ("OK: {0} applied, {1} already applied, {2} via 3-way, {3} new file(s) copied." -f $applied, $skipped, $threeWay.Count, $copied) -ForegroundColor Green
exit 0
