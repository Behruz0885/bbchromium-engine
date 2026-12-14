<#
.SYNOPSIS
  Stage the build output into a folder "bbchromium" and zip it.

.DESCRIPTION
  Output (in -Dist, default <engine>\dist, which gets a .gitignore of "*"):
    bbchromium-<version>-win-x64.zip                    never contains a Widevine CDM -> safe to upload
    bbchromium-<version>-win-x64-LOCAL-widevine.zip     contains WidevineCdm copied from the user's Google Chrome
                                                         (LOCAL USE ONLY: the CDM is NOT redistributable)
  The CDM is copied ONLY if a Google Chrome install with WidevineCdm\manifest.json is found AND -NoWidevine
  is absent. CI always passes -NoWidevine; with -NoWidevine the finished zip is re-opened and the script
  fails if any entry path contains "WidevineCdm".

  What goes into the folder is an allow-list of top-level files of out\<OutName> (chrome.exe, chrome_proxy.exe,
  notification_helper.exe, chrome_pwa_launcher.exe, every dll/pak/bin/dat/manifest, vk_swiftshader_icd.json) plus the directories
  locales, Extensions, MEIPreload, IwaKeyDistribution, PrivacySandboxAttestationsPreloaded. The list is aligned with
  chrome/installer/mini_installer/chrome.release of the tag (see the comment at $required). Everything else is listed as
  "not packaged" so a first build can reveal a missing runtime file.
  UNVERIFIED without a build: which of these files the build really emits (the script fails only for the REQUIRED ones).
  -AllowMissing (used by ci-stage.ps1): a missing REQUIRED file other than chrome.exe / chrome.dll is only a warning (and is recorded as
  missing_required= in BUILD-INFO.txt), so a finished multi-hour hosted build is never thrown away because of an unverified list entry.

  Windows PowerShell 5.1 and PowerShell 7 compatible.
#>
[CmdletBinding()]
param(
    [string]$Src = $(if ($env:BB_SRC) { $env:BB_SRC } else { 'C:\cr\src' }),
    [string]$OutName = 'bb',
    [string]$Dist = '',
    [string]$ChromeInstallDir = '',
    [switch]$NoWidevine,
    # CI (ci-stage.ps1): a missing file of the UNVERIFIED required list below must not throw away a finished multi-hour build
    # whose objects live only in a state artifact: warn, record it in BUILD-INFO.txt and still produce the zip.
    # chrome.exe and chrome.dll stay mandatory.
    [switch]$AllowMissing
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

# NOT in the param() default: under `powershell.exe -File` (Windows PowerShell 5.1) $PSScriptRoot is empty while the
# param defaults are evaluated.
if (-not $Dist) { $Dist = Join-Path (Split-Path -Parent $PSScriptRoot) 'dist' }

function Fail([string]$m) {
    Write-Host "package.ps1: $m" -ForegroundColor Red
    exit 1
}

$out = Join-Path $Src ("out\" + $OutName)
if (-not (Test-Path -LiteralPath (Join-Path $out 'chrome.exe'))) { Fail "chrome.exe not found in '$out'. Build first (scripts\build.ps1)." }

# ---- version ------------------------------------------------------------------------------------
$v = @{}
foreach ($line in (Get-Content -LiteralPath (Join-Path $Src 'chrome\VERSION'))) {
    if ($line -match '^\s*(MAJOR|MINOR|BUILD|PATCH)\s*=\s*(\d+)\s*$') { $v[$Matches[1]] = $Matches[2] }
}
foreach ($k in @('MAJOR', 'MINOR', 'BUILD', 'PATCH')) { if (-not $v.ContainsKey($k)) { Fail "chrome\VERSION lacks $k" } }
$version = '{0}.{1}.{2}.{3}' -f $v['MAJOR'], $v['MINOR'], $v['BUILD'], $v['PATCH']

# ---- required runtime files -----------------------------------------------------------------------
# Authoritative list: chrome/installer/mini_installer/chrome.release at tag 159.0.8154.59 ([GENERAL] + [HIDPI] sections; the
# [GOOGLE_CHROME] files elevation_service/elevated_tracing_service/os_update_handler/chromecompaneros are branded-only and
# are deliberately NOT packaged; [FFMPEG] ffmpeg.dll exists only in component builds; [DXC] dxcompiler.dll only with
# dawn_use_built_dxc, any *.dll that exists is kept anyway).
# '<version>.manifest' is the side-by-side version assembly that chrome.exe's manifest depends on
# (chrome/app/version_assembly/BUILD.gn: "$root_build_dir/$chrome_version_full.manifest"); without it chrome.exe does not start.
$required = @('chrome.exe', 'chrome.dll', 'chrome_elf.dll', "$version.manifest", 'libEGL.dll', 'libGLESv2.dll',
    'resources.pak', 'chrome_100_percent.pak', 'icudtl.dat', 'v8_context_snapshot.bin', 'locales\en-US.pak')
$missing = @($required | Where-Object { -not (Test-Path -LiteralPath (Join-Path $out $_)) })
$hardMissing = @($missing | Where-Object { $_ -eq 'chrome.exe' -or $_ -eq 'chrome.dll' })
if ($missing.Count -gt 0 -and ((-not $AllowMissing) -or $hardMissing.Count -gt 0)) {
    Fail ("required runtime file(s) missing in ${out}: " + ($missing -join ', '))
}
if ($missing.Count -gt 0) {
    Write-Host ("WARNING (-AllowMissing): required runtime file(s) missing in ${out}, the zip is probably NOT runnable: " + ($missing -join ', ')) -ForegroundColor Yellow
}
# expected by chrome.release but not fatal: warn so that a first run shows what is absent
$expected = @('chrome_200_percent.pak', 'chrome_proxy.exe', 'chrome_wer.dll', 'd3dcompiler_47.dll', 'vk_swiftshader.dll', 'vk_swiftshader_icd.json',
    'vulkan-1.dll', 'notification_helper.exe', 'chrome_pwa_launcher.exe', 'eventlog_provider.dll')
$absent = @($expected | Where-Object { -not (Test-Path -LiteralPath (Join-Path $out $_)) })
if ($absent.Count -gt 0) { Write-Host ("WARNING: listed in chrome.release but not found in ${out}: " + ($absent -join ', ')) -ForegroundColor Yellow }

# ---- stage ---------------------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath $Dist)) { New-Item -ItemType Directory -Path $Dist -Force | Out-Null }
$Dist = (Resolve-Path -LiteralPath $Dist).Path
$gi = Join-Path $Dist '.gitignore'
if (-not (Test-Path -LiteralPath $gi)) { [System.IO.File]::WriteAllText($gi, "*`n") }

$stage = Join-Path $Dist 'bbchromium'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null

$exeAllow = @('chrome.exe', 'chrome_proxy.exe', 'notification_helper.exe', 'chrome_pwa_launcher.exe')
$extAllow = @('.dll', '.pak', '.bin', '.dat', '.manifest')
$copied = New-Object System.Collections.Generic.List[string]
$dropped = New-Object System.Collections.Generic.List[string]
foreach ($f in (Get-ChildItem -LiteralPath $out -File)) {
    $ext = $f.Extension.ToLowerInvariant()
    $keep = $false
    if ($ext -eq '.exe') { $keep = ($exeAllow -contains $f.Name.ToLowerInvariant()) }
    elseif ($f.Name -ieq 'vk_swiftshader_icd.json') { $keep = $true }
    elseif ($extAllow -contains $ext) { $keep = $true }
    if ($keep) {
        Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $stage $f.Name)
        $copied.Add($f.Name)
    }
    else { $dropped.Add($f.Name) }
}
# directories from chrome.release: locales, Extensions, MEIPreload, IwaKeyDistribution (PrivacySandboxAttestationsPreloaded: not in
# chrome.release at this tag, kept if present)
foreach ($d in @('locales', 'Extensions', 'MEIPreload', 'IwaKeyDistribution', 'PrivacySandboxAttestationsPreloaded')) {
    $dp = Join-Path $out $d
    if (Test-Path -LiteralPath $dp) { Copy-Item -LiteralPath $dp -Destination (Join-Path $stage $d) -Recurse }
}
Write-Host ("Packaged {0} top-level file(s)." -f $copied.Count)
$dropShow = @($dropped | Where-Object { $_ -notmatch '\.(lib|pdb|ninja|stamp|obj|o|d|runtime_deps|json|txt|py)$' })
if ($dropShow.Count -gt 0) { Write-Host ("Not packaged (top-level, verify nothing needed is here): " + (($dropShow | Select-Object -First 40) -join ', ')) }

# ---- provenance ----------------------------------------------------------------------------------
$argsFile = Join-Path $out 'args.gn'
$argsHash = ''
if (Test-Path -LiteralPath $argsFile) { $argsHash = (Get-FileHash -LiteralPath $argsFile -Algorithm SHA256).Hash }
$info = @(
    'bbchromium (BrowserBest Chromium)',
    "chromium_version=$version",
    ('built_at=' + (Get-Date).ToUniversalTime().ToString('s') + 'Z'),
    "args_gn_sha256=$argsHash",
    ('missing_required=' + ($missing -join ',')),
    'Driven by --bb-profile=<base64url(JSON)>; without it this is vanilla Chromium.'
)
[System.IO.File]::WriteAllText((Join-Path $stage 'BUILD-INFO.txt'), (($info -join "`r`n") + "`r`n"))

# ---- Widevine (local only) --------------------------------------------------------------------------
$withWidevine = $false
if (-not $NoWidevine) {
    $roots = @()
    if ($ChromeInstallDir) { $roots += $ChromeInstallDir }
    $roots += (Join-Path $env:ProgramFiles 'Google\Chrome\Application')
    if (${env:ProgramFiles(x86)}) { $roots += (Join-Path ${env:ProgramFiles(x86)} 'Google\Chrome\Application') }
    if ($env:LOCALAPPDATA) { $roots += (Join-Path $env:LOCALAPPDATA 'Google\Chrome\Application') }
    foreach ($r in $roots) {
        if (-not (Test-Path -LiteralPath $r)) { continue }
        $cands = @(Get-ChildItem -LiteralPath $r -Directory | Where-Object { $_.Name -match '^\d+(\.\d+){3}$' } |
            Sort-Object { [version]$_.Name } -Descending)
        foreach ($c in $cands) {
            $cdm = Join-Path $c.FullName 'WidevineCdm'
            if (Test-Path -LiteralPath (Join-Path $cdm 'manifest.json')) {
                Copy-Item -LiteralPath $cdm -Destination (Join-Path $stage 'WidevineCdm') -Recurse
                [System.IO.File]::WriteAllText((Join-Path $stage 'WIDEVINE-LOCAL-ONLY.txt'),
                    "WidevineCdm was copied from the local Google Chrome $($c.Name). It is NOT redistributable: never upload or commit this folder or its zip.`r`n")
                Write-Host ("Widevine CDM copied from " + $c.FullName) -ForegroundColor Yellow
                $withWidevine = $true
                break
            }
        }
        if ($withWidevine) { break }
    }
    if (-not $withWidevine) { Write-Host 'No Google Chrome with WidevineCdm found: packaging without Widevine.' }
}

# ---- zip -------------------------------------------------------------------------------------------
$zipName = "bbchromium-$version-win-x64.zip"
if ($withWidevine) { $zipName = "bbchromium-$version-win-x64-LOCAL-widevine.zip" }
$zip = Join-Path $Dist $zipName
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [System.IO.Compression.CompressionLevel]::Optimal, $true)

if ($NoWidevine -or -not $withWidevine) {
    $za = [System.IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $bad = @($za.Entries | Where-Object { $_.FullName -match 'WidevineCdm|widevinecdm' })
    }
    finally { $za.Dispose() }
    if ($bad.Count -gt 0) {
        Remove-Item -LiteralPath $zip -Force
        Fail 'Widevine files found in a zip that must not contain them; zip deleted.'
    }
}

$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
[System.IO.File]::WriteAllText($zip + '.sha256', ($hash + '  ' + $zipName + "`n"))
Write-Host ''
Write-Host ("ZIP     : {0}" -f $zip)
Write-Host ("SIZE    : {0:N1} MB" -f ((Get-Item -LiteralPath $zip).Length / 1MB))
Write-Host ("SHA256  : {0}" -f $hash)
if ($withWidevine) { Write-Host 'WARNING: this zip contains the Widevine CDM. LOCAL USE ONLY. Do not upload, commit or share it.' -ForegroundColor Yellow }
if ($env:GITHUB_OUTPUT) {
    Add-Content -Path $env:GITHUB_OUTPUT -Value ("zip=" + $zip)
}
exit 0
