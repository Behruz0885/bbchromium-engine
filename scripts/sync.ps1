<#
.SYNOPSIS
  Fetch a pinned depot_tools and a no-history Chromium checkout of ONE release tag (gclient flow).

.DESCRIPTION
  Layout created under -Root (default C:\cr, must be a short path without spaces):
    <Root>\depot_tools   pinned to the revision DEPS of 159.0.8154.59 uses (src/third_party/depot_tools)
    <Root>\.gclient      one solution "src", managed=False (we clone src ourselves, gclient syncs the DEPS)
    <Root>\src           shallow clone of the tag, plus every DEPS dependency fetched with --no-history

  Requires: git on PATH, Windows 10/11, NTFS, network. DOES NOT install Visual Studio or the Windows SDK
  (see docs\BUILD.md). Run from any shell; gclient itself is executed through cmd.exe because depot_tools
  documents that its first-run bootstrap may not work from PowerShell.

  depot_tools bootstrap (review 2): the pinned depot_tools' gclient.bat skips update_depot_tools.bat (and with it
  bootstrap\win_tools.bat) when DEPOT_TOOLS_UPDATE=0. That bootstrap is what creates python3_bin_reldir.txt, the
  CIPD CPython and the python3.bat / git.bat wrappers; without it gn.bat / ninja.bat / autoninja.bat stop with
  "python3_bin_reldir.txt not found" and the DEPS hooks ("python3 src/build/...") run against whatever python3 is on PATH.
  This script therefore runs bootstrap\win_tools.bat once, directly (it does not touch the pinned git revision).

  gclient_scm.py (pinned depot_tools) never resets or updates a solution with managed=False ("unmanaged solution;
  skipping"), so `gclient sync --force --reset` does NOT revert the patches that apply-patches.ps1 put into src.
  Re-running this script with a different -Tag resets src itself (discards the patches); run apply-patches.ps1 again.

  -ToolsOnly only prepares depot_tools (used by CI when the source tree is restored from an artifact).
  Windows PowerShell 5.1 and PowerShell 7 compatible.
#>
[CmdletBinding()]
param(
    [string]$Root = 'C:\cr',
    [string]$Tag = '159.0.8154.59',
    # src/third_party/depot_tools pin in DEPS at tag 159.0.8154.59
    [string]$DepotToolsRev = 'c4cdaeebba9b9ed92d041997317ffdbd042158ac',
    [int]$MinFreeGB = 110,
    [switch]$ToolsOnly,
    [switch]$SkipHooks
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

# Resolve the real git.exe BEFORE depot_tools is on PATH: after the bootstrap depot_tools contains git.bat, a cmd.exe
# wrapper in which '^' is an escape character and '%' is expanded. Calling git.exe directly avoids both.
$script:GitExe = 'git'
$gitCmd = Get-Command git.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
if ($gitCmd) { $script:GitExe = $gitCmd.Source }
elseif (-not (Get-Command git -ErrorAction SilentlyContinue)) { throw 'git.exe not found on PATH.' }

function Invoke-Native {
    # Runs a native command, throws on a non-zero exit code. ErrorActionPreference is 'Continue' only inside this
    # function: Windows PowerShell 5.1 converts native stderr (git/gclient progress) into terminating errors when the
    # script runs under 'Stop' and stderr is redirected; the exit code is the only success criterion here.
    param([string]$Exe, [string[]]$Arguments, [string]$WorkDir)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    if ($WorkDir) { Push-Location $WorkDir }
    try {
        & $Exe @Arguments
        $code = $LASTEXITCODE
    }
    finally {
        if ($WorkDir) { Pop-Location }
        $ErrorActionPreference = $prev
    }
    if ($code -ne 0) {
        throw ("Command failed with exit code {0}: {1} {2}" -f $code, $Exe, ($Arguments -join ' '))
    }
}

function Invoke-Git {
    param([string[]]$Arguments)
    Invoke-Native $script:GitExe $Arguments
}

function Get-GitText {
    # stdout of a git command, trimmed; $null when git exits non-zero or prints nothing. stderr is discarded.
    param([string[]]$Arguments)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & $script:GitExe @Arguments 2>$null
        $code = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $prev
    }
    if ($code -ne 0 -or $null -eq $out) { return $null }
    $text = (($out | ForEach-Object { [string]$_ }) -join "`n").Trim()
    if ($text -eq '') { return $null }
    return $text
}

function Invoke-Cmd {
    param([string]$CommandLine, [string]$WorkDir)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    Push-Location $WorkDir
    try {
        & cmd.exe /d /c $CommandLine
        $code = $LASTEXITCODE
    }
    finally {
        Pop-Location
        $ErrorActionPreference = $prev
    }
    if ($code -ne 0) {
        throw ("cmd failed with exit code {0}: {1}" -f $code, $CommandLine)
    }
}

if ($Root -match '\s') { throw "Root '$Root' contains whitespace; Chromium requires a path without spaces." }

if (-not (Test-Path -LiteralPath $Root)) { New-Item -ItemType Directory -Path $Root | Out-Null }
$Root = (Resolve-Path -LiteralPath $Root).Path

# ---- disk preflight ----------------------------------------------------------------------------
$driveName = $Root.Substring(0, 1)
$drive = Get-PSDrive -Name $driveName -ErrorAction SilentlyContinue
if ($drive) {
    $freeGB = [math]::Round($drive.Free / 1GB, 1)
    Write-Host ("Free space on {0}: = {1} GB (need >= {2} GB for checkout + out dir)" -f $driveName, $freeGB, $MinFreeGB)
    if (-not $ToolsOnly -and $freeGB -lt $MinFreeGB) {
        throw ("Not enough free disk on {0}: ({1} GB < {2} GB). A no-history checkout plus a symbol_level=0 release build needs roughly 100 GB." -f $driveName, $freeGB, $MinFreeGB)
    }
}

# ---- git settings recommended by docs/windows_build_instructions.md --------------------------
Invoke-Git @('config', '--global', 'core.autocrlf', 'false')
Invoke-Git @('config', '--global', 'core.filemode', 'false')
Invoke-Git @('config', '--global', 'core.preloadindex', 'true')
Invoke-Git @('config', '--global', 'core.fscache', 'true')
Invoke-Git @('config', '--global', 'core.longpaths', 'true')

# ---- depot_tools (pinned) ----------------------------------------------------------------------
$dt = Join-Path $Root 'depot_tools'
if (-not (Test-Path -LiteralPath (Join-Path $dt '.git'))) {
    Invoke-Git @('clone', '--quiet', 'https://chromium.googlesource.com/chromium/tools/depot_tools.git', $dt)
}
$head = Get-GitText @('-C', $dt, 'rev-parse', 'HEAD')
if ($head -ne $DepotToolsRev) {
    Invoke-Git @('-C', $dt, 'fetch', '--quiet', 'origin')
    Invoke-Git @('-C', $dt, '-c', 'advice.detachedHead=false', 'checkout', '--quiet', $DepotToolsRev)
}

# First-run bootstrap (see .DESCRIPTION). Idempotent: skipped once python3_bin_reldir.txt exists. win_tools.bat installs
# the CIPD CPython 3 into depot_tools\bootstrap-*_bin and writes python3.bat, git.bat, python3_bin_reldir.txt. It needs
# git.exe on PATH (it looks for Git for Windows / MSYS2 outside depot_tools) and network access to CIPD.
$bootstrapMarker = Join-Path $dt 'python3_bin_reldir.txt'
if (-not (Test-Path -LiteralPath $bootstrapMarker)) {
    Write-Host 'Bootstrapping depot_tools (CIPD CPython 3, python3.bat/git.bat wrappers) ...'
    Invoke-Cmd ('"' + (Join-Path $dt 'bootstrap\win_tools.bat') + '"') $dt
    if (-not (Test-Path -LiteralPath $bootstrapMarker)) {
        throw "depot_tools bootstrap finished without creating $bootstrapMarker (is Git for Windows installed and on PATH?)."
    }
}

$env:PATH = $dt + ';' + $env:PATH
$env:DEPOT_TOOLS_UPDATE = '0'            # keep depot_tools on the pinned revision
$env:DEPOT_TOOLS_WIN_TOOLCHAIN = '0'     # use the locally installed Visual Studio + Windows SDK
$env:GCLIENT_SUPPRESS_GIT_VERSION_WARNING = '1'

if ($ToolsOnly) {
    Write-Host "depot_tools ready at $dt (pinned $DepotToolsRev)."
    return
}

# ---- .gclient ----------------------------------------------------------------------------------
$gclientFile = Join-Path $Root '.gclient'
if (-not (Test-Path -LiteralPath $gclientFile)) {
    $gclient = @(
        'solutions = [',
        '  {',
        '    "name": "src",',
        '    "url": "https://chromium.googlesource.com/chromium/src.git",',
        '    "managed": False,',
        '    "custom_deps": {},',
        '    "custom_vars": {},',
        '  },',
        ']'
    ) -join "`n"
    [System.IO.File]::WriteAllText($gclientFile, $gclient + "`n", (New-Object System.Text.UTF8Encoding($false)))
}

# ---- src: shallow clone of exactly the tag -----------------------------------------------------
$src = Join-Path $Root 'src'
if (-not (Test-Path -LiteralPath (Join-Path $src '.git'))) {
    Write-Host "Cloning chromium/src at tag $Tag (depth 1)..."
    Invoke-Git @('-c', 'advice.detachedHead=false', 'clone', '--depth', '1', '--branch', $Tag,
        'https://chromium.googlesource.com/chromium/src.git', $src)
}
else {
    # rev-list instead of rev-parse "<tag>^{commit}": no '^' on the command line (cmd.exe escape character if git.bat is used).
    $wanted = Get-GitText @('-C', $src, 'rev-list', '-n', '1', "refs/tags/$Tag")
    if (-not $wanted) {
        Invoke-Git @('-C', $src, 'fetch', '--depth', '1', 'origin', "refs/tags/${Tag}:refs/tags/$Tag")
        $wanted = Get-GitText @('-C', $src, 'rev-list', '-n', '1', "refs/tags/$Tag")
        if (-not $wanted) { throw "tag $Tag not found in $src after fetch." }
    }
    $cur = Get-GitText @('-C', $src, 'rev-parse', 'HEAD')
    if ($cur -ne $wanted) {
        Write-Host "Checking out tag $Tag in existing tree (discarding local changes)."
        Invoke-Git @('-C', $src, 'reset', '--hard', '--quiet')
        Invoke-Git @('-C', $src, '-c', 'advice.detachedHead=false', 'checkout', '--quiet', $Tag)
    }
}
$ver = Get-Content -LiteralPath (Join-Path $src 'chrome\VERSION') | Where-Object { $_ -match '=' }
Write-Host ("chrome/VERSION: " + ($ver -join ' '))

# ---- DEPS ---------------------------------------------------------------------------------------
# A 30-40 GB sync over many hosts: retry twice (gclient sync --force is idempotent).
$attempt = 0
while ($true) {
    $attempt++
    try {
        Invoke-Cmd 'gclient sync --nohooks --no-history -D --force --reset' $Root
        break
    }
    catch {
        if ($attempt -ge 3) { throw }
        Write-Host ("gclient sync failed (attempt {0}/3): {1}; retrying in 60 s" -f $attempt, $_.Exception.Message) -ForegroundColor Yellow
        Start-Sleep -Seconds 60
    }
}
if (-not (Test-Path -LiteralPath (Join-Path $src 'build\config\gclient_args.gni'))) {
    throw 'gclient sync finished but src\build\config\gclient_args.gni is missing (DEPS gclient_gn_args_file); gn gen would fail.'
}
if (-not $SkipHooks) {
    Invoke-Cmd 'gclient runhooks' $Root
}
Write-Host "Sync complete: $src"
