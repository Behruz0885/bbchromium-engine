<#
.SYNOPSIS
  gn gen + autoninja for the bbchromium engine (Windows x64, release, symbol_level=0).

.DESCRIPTION
  -KeepGoing N appends ninja's "-k N" (use 0 for the first build of unverified patches: one run reports every failing compile).
  Exit codes: 0 = built, 124 = stopped by -TimeBoxMinutes (re-run to resume; ninja is incremental),
              anything else = failure (ninja / gn exit code, or 2 for a missing prerequisite).

  Memory guidance (the part people get wrong):
    * a Chromium C++ compile job needs about 1.5 GB RAM (UNVERIFIED rule of thumb); for a Windows link without LTO the
      tree's own default budget is 10 GB per link (build/toolchain/concurrent_links.gni:68-69, is_win, x64).
    * default -Jobs = min(logical CPUs, floor(RAM_GB / 1.6)), at least 1. 16 GB RAM / 4 vCPU -> 4.
      32 vCPU / 64 GB -> 32. If the machine starts swapping, lower -Jobs and pass -ConcurrentLinks 1.
    * concurrent_links (build/toolchain/concurrent_links.gni:21) defaults to a value computed from RAM;
      -ConcurrentLinks N overrides it by appending it to args.gn.

  Prerequisites (see docs\BUILD.md): depot_tools on PATH (scripts\sync.ps1 does it for its own session; this
  script finds <Root>\depot_tools next to -Src if PATH has none), Visual Studio 2026 (or 2022) with
  "Desktop development with C++" + ATL/MFC, and Windows SDK 10.0.28000.0 incl. Debugging Tools.

  Windows PowerShell 5.1 and PowerShell 7 compatible.
#>
[CmdletBinding()]
param(
    [string]$Src = $(if ($env:BB_SRC) { $env:BB_SRC } else { 'C:\cr\src' }),
    [string]$OutName = 'bb',
    [string]$Target = 'chrome',
    [int]$Jobs = 0,
    [int]$ConcurrentLinks = 0,
    [int]$TimeBoxMinutes = 0,
    # ninja -k N ("keep going until N jobs fail"; 0 = never stop): FIRST BUILD of unverified patches -> pass 0 so ONE run lists every
    # failing compile instead of stopping at the first. -1 (default) = ninja's default (-k 1). Not used by the CI stages.
    [int]$KeepGoing = -1,
    # string, not [bool]: under `powershell.exe -File` a [bool] parameter cannot be bound from '$false' / '0' / 'false'.
    # Accepted as "off": false, 0, no, off, $false (case-insensitive); everything else (and a real [bool] $true) means on.
    [string]$ProprietaryCodecs = 'true',
    [string]$ArgsFile = '',
    [switch]$GenOnly
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

# NOT in the param() default: under `powershell.exe -File` (Windows PowerShell 5.1) $PSScriptRoot is empty while the
# param defaults are evaluated.
if (-not $ArgsFile) { $ArgsFile = Join-Path $PSScriptRoot 'args.gn' }

function Fail([string]$m, [int]$code) {
    Write-Host "build.ps1: $m" -ForegroundColor Red
    exit $code
}

# ---- paths ------------------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath (Join-Path $Src 'BUILD.gn'))) { Fail "Chromium tree not found at '$Src' (set -Src or BB_SRC)." 2 }
$Src = (Resolve-Path -LiteralPath $Src).Path
if (-not (Test-Path -LiteralPath $ArgsFile)) { Fail "args file not found: $ArgsFile" 2 }

# ---- environment: use the installed Visual Studio, pinned depot_tools ------------------------------
$env:DEPOT_TOOLS_WIN_TOOLCHAIN = '0'
$env:DEPOT_TOOLS_UPDATE = '0'
$env:GYP_MSVS_VERSION = ''
$rootDir = Split-Path -Parent $Src
$dt = Join-Path $rootDir 'depot_tools'
if ((Test-Path -LiteralPath $dt) -and ($env:PATH -notlike ('*' + $dt + '*'))) { $env:PATH = $dt + ';' + $env:PATH }
foreach ($tool in @('gn', 'autoninja')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { Fail "'$tool' not found on PATH. Run scripts\sync.ps1 first or add depot_tools to PATH." 2 }
}

# build/vs_toolchain.py reads vs2026_install / vs2022_install (see _GenerateCandidatePaths)
$pf = $env:ProgramFiles
if (-not $env:vs2026_install -and -not $env:vs2022_install) {
    foreach ($ed in @('Enterprise', 'Professional', 'Community', 'BuildTools')) {
        $p26 = Join-Path $pf ("Microsoft Visual Studio\18\" + $ed)
        if (Test-Path -LiteralPath $p26) { $env:vs2026_install = $p26; break }
    }
    if (-not $env:vs2026_install) {
        foreach ($ed in @('Enterprise', 'Professional', 'Community', 'BuildTools')) {
            $p22 = Join-Path $pf ("Microsoft Visual Studio\2022\" + $ed)
            if (Test-Path -LiteralPath $p22) { $env:vs2022_install = $p22; break }
        }
    }
}
if (-not $env:vs2026_install -and -not $env:vs2022_install) {
    Write-Host 'WARNING: no Visual Studio 2026/2022 found in the default location; vs_toolchain.py will search by itself.' -ForegroundColor Yellow
}
# build/vs_toolchain.py SetEnvironmentAndGetSDKDir(): WINDOWSSDKDIR if set, else %ProgramFiles(x86)%\Windows Kits\10
$sdkRoot = $env:WINDOWSSDKDIR
if (-not $sdkRoot) { $sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10' }
if (-not (Test-Path -LiteralPath (Join-Path $sdkRoot 'Include\10.0.28000.0'))) {
    Fail ("Windows SDK 10.0.28000.0 not found under '$sdkRoot'. build/toolchain/win/setup_toolchain.py:24 and base/win/windows_version.cc:31 require it. " +
        'Install it (scripts\install-winsdk.ps1 or Visual Studio Installer) incl. "Debugging Tools for Windows".') 2
}
# build/vs_toolchain.py _CopyDebugger() raises when <SDK>\Debuggers\x64\dbghelp.dll is missing (copy_dlls step of the build).
if (-not (Test-Path -LiteralPath (Join-Path $sdkRoot 'Debuggers\x64\dbghelp.dll'))) {
    Fail ("'$sdkRoot\Debuggers\x64\dbghelp.dll' not found: install the 'Debugging Tools for Windows' feature of Windows SDK 10.0.28000.0 " +
        '(build/vs_toolchain.py _CopyDebugger needs it).') 2
}
# What scripts\sync.ps1 must have produced: gclient_args.gni (gclient_gn_args_file, DEPS:39) and the DEPS-managed clang.
if (-not (Test-Path -LiteralPath (Join-Path $Src 'build\config\gclient_args.gni'))) {
    Fail "src\build\config\gclient_args.gni missing: 'gclient sync' has not completed in '$Src' (run scripts\sync.ps1)." 2
}
if (-not (Test-Path -LiteralPath (Join-Path $Src 'third_party\llvm-build\Release+Asserts'))) {
    Fail "src\third_party\llvm-build\Release+Asserts missing: gclient hooks/GCS deps did not run (run scripts\sync.ps1 without -SkipHooks)." 2
}

# ---- job count ---------------------------------------------------------------------------------
$cpu = [Environment]::ProcessorCount
$ramGB = 8
try { $ramGB = [math]::Floor((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB) } catch { }
if ($Jobs -le 0) {
    $byRam = [math]::Floor($ramGB / 1.6)
    $Jobs = [int][math]::Max(1, [math]::Min($cpu, $byRam))
}
Write-Host ("Machine: {0} logical CPUs, {1} GB RAM -> -j {2}" -f $cpu, $ramGB, $Jobs)

# ---- args.gn -------------------------------------------------------------------------------------
$outDir = Join-Path $Src ("out\" + $OutName)
if (-not (Test-Path -LiteralPath $outDir)) { New-Item -ItemType Directory -Path $outDir -Force | Out-Null }
$argsText = [System.IO.File]::ReadAllText($ArgsFile)
$codecsOn = -not (@('false', '0', 'no', 'off', '$false') -contains $ProprietaryCodecs.Trim().ToLowerInvariant())
if (-not $codecsOn) {
    $argsText = $argsText -replace '(?m)^proprietary_codecs\s*=\s*true', 'proprietary_codecs = false'
    $argsText = $argsText -replace '(?m)^ffmpeg_branding\s*=\s*"Chrome"', 'ffmpeg_branding = "Chromium"'
    Write-Host 'Codecs: proprietary_codecs=false, ffmpeg_branding="Chromium" (no H.264/AAC).' -ForegroundColor Yellow
}
if ($ConcurrentLinks -gt 0) { $argsText = $argsText.TrimEnd() + "`nconcurrent_links = $ConcurrentLinks`n" }
$argsOut = Join-Path $outDir 'args.gn'
$old = ''
if (Test-Path -LiteralPath $argsOut) { $old = [System.IO.File]::ReadAllText($argsOut) }
if ($old -ne $argsText) {
    [System.IO.File]::WriteAllText($argsOut, $argsText, (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "Wrote $argsOut"
}

Push-Location $Src
try {
    Write-Host '== gn gen =='
    & cmd.exe /d /c ('gn gen out\' + $OutName + ' --fail-on-unused-args')
    if ($LASTEXITCODE -ne 0) { Fail "gn gen failed ($LASTEXITCODE)." $LASTEXITCODE }
    if ($GenOnly) { Write-Host 'gn gen done (-GenOnly).'; exit 0 }

    Write-Host "== autoninja -C out\$OutName $Target -j $Jobs =="
    $cmdLine = ('/d /c autoninja -C out\' + $OutName + ' ' + $Target + ' -j ' + $Jobs)
    if ($KeepGoing -ge 0) {
        $cmdLine += (' -k ' + $KeepGoing)
        Write-Host ("ninja -k {0}: the build continues past failed steps; the exit code is still non-zero if any step failed." -f $KeepGoing)
    }
    # System.Diagnostics.Process instead of Start-Process -PassThru: in Windows PowerShell 5.1 Start-Process returns an
    # ExitCode of $null when the child exits before PowerShell opened its handle (reproduced with a fast-failing
    # autoninja: "failed with exit code ." and a process exit code of 0). UseShellExecute=false without redirection
    # keeps the child on this console / CI log.
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = (Join-Path $env:SystemRoot 'System32\cmd.exe')
    $psi.Arguments = $cmdLine
    $psi.WorkingDirectory = $Src
    $psi.UseShellExecute = $false
    $proc = [System.Diagnostics.Process]::Start($psi)
    if ($TimeBoxMinutes -gt 0) {
        $ms = [int64]$TimeBoxMinutes * 60 * 1000
        if (-not $proc.WaitForExit([int][math]::Min($ms, [int]::MaxValue))) {
            Write-Host ("Time box of {0} min reached: stopping the build (ninja is incremental, completed steps are kept)." -f $TimeBoxMinutes) -ForegroundColor Yellow
            & taskkill.exe /T /F /PID $proc.Id | Out-Null
            Start-Sleep -Seconds 5
            # a killed compile leaves no .ninja_log entry, so ninja redoes exactly those steps on resume
            exit 124
        }
    }
    else {
        $proc.WaitForExit()
    }
    $code = $proc.ExitCode
    if ($null -eq $code) { $code = 1 }
    if ($code -ne 0) { Fail "autoninja failed with exit code $code." $code }
    Write-Host ("BUILD OK: " + (Join-Path $outDir 'chrome.exe')) -ForegroundColor Green
    exit 0
}
finally {
    Pop-Location
}
