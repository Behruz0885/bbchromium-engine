<#
.SYNOPSIS
  Install Windows SDK 10.0.28000.0 (required by Chromium 159.0.8154.59) on a CI runner / VM if it is missing.

.DESCRIPTION
  The tree requires exactly this SDK generation:
    build/vs_toolchain.py:63            SDK_VERSION = '10.0.28000.0'
    build/toolchain/win/setup_toolchain.py:24  SDK_VERSION = '10.0.28000.0'
    base/win/windows_version.cc:31      #error Windows 10.0.28000.0 SDK or higher required.
  The installer URL and the feature list are copied from the PRIMARY source
  ungoogled-chromium-windows/.github/actions/prepare/action.yml (fetched 2026-12-14). Microsoft may rotate the
  URL: if the download fails, install "Windows 11 SDK (10.0.28000.x)" with Visual Studio Installer or from the
  Windows SDK archive and keep "Debugging Tools for Windows".
  Needs administrator rights. Features: Desktop C++ x64 + x86, Debugging Tools, UWP C++ (winrt headers).
  The Debugging Tools are mandatory: build/vs_toolchain.py _CopyDebugger() raises when <SDK>\Debuggers\x64\dbghelp.dll is missing.
  winsdksetup.exe from this URL is an evergreen web installer: if Microsoft ships a newer SDK than 10.0.28000.x the check
  for Include\10.0.28000.0 below fails (same exposure as the primary source); then install 10.0.28000.x from the SDK archive.
#>
[CmdletBinding()]
param(
    [string]$Url = 'https://download.microsoft.com/download/38ab8f6d-3676-4860-ae84-3361308b9d7f/KIT_BUNDLE_WINDOWSSDK_MEDIACREATION/winsdksetup.exe'
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$inc = Join-Path $kits 'Include\10.0.28000.0'
$dbg = Join-Path $kits 'Debuggers\x64\dbghelp.dll'
if ((Test-Path -LiteralPath $inc) -and (Test-Path -LiteralPath $dbg)) {
    Write-Host 'Windows SDK 10.0.28000.0 (with Debugging Tools) already installed.'
    exit 0
}

$ProgressPreference = 'SilentlyContinue'   # Windows PowerShell 5.1: the progress bar makes Invoke-WebRequest very slow
$installer = Join-Path $env:TEMP 'winsdksetup.exe'
Write-Host "Downloading $Url"
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
Invoke-WebRequest -Uri $Url -OutFile $installer -UseBasicParsing

$features = '/features OptionId.DesktopCPPx64 OptionId.DesktopCPPx86 OptionId.WindowsDesktopDebuggers OptionId.UWPCPP /q /norestart /ceip off'
Write-Host "Running winsdksetup.exe $features"
$p = Start-Process -FilePath $installer -ArgumentList $features -PassThru -Wait
# 3010 = success, reboot required (not needed for a build)
if ($p.ExitCode -ne 0 -and $p.ExitCode -ne 3010) { throw "winsdksetup.exe failed with exit code $($p.ExitCode)" }
if (-not (Test-Path -LiteralPath $inc)) { throw 'SDK 10.0.28000.0 not found after install.' }
if (-not (Test-Path -LiteralPath $dbg)) { throw "Debugging Tools missing after install: $dbg (feature OptionId.WindowsDesktopDebuggers)." }
Write-Host 'Windows SDK 10.0.28000.0 installed.'
exit 0
