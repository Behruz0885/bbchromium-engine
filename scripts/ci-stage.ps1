<#
.SYNOPSIS
  One stage of the staged CI build: (sync + patch on stage 1) -> time-boxed build -> package OR pack state.

.DESCRIPTION
  Called by .github\workflows\build-stage.yml. Contract with the workflow:
    * if the source tree was restored from the previous stage's artifact it already exists at <Root>\src
    * writes finished=true|false (and zip=<path> when finished) and state_saved=true (when it packed a state) to $env:GITHUB_OUTPUT
    * when not finished it leaves a 7z volume set in -StateDir (the workflow uploads it as bb-state-<N>)
    * exit code 0 = stage ended normally (finished or not), non-zero = real failure (a failed BUILD still packs its state first)

  Time budget: the job has -StageLimitMinutes (hosted runners: 355 of the 360 minute maximum). The build is stopped
  when (limit - ReserveMinutes) minutes have elapsed since $env:STAGE_T0 (set by the workflow at job start), leaving
  -ReserveMinutes for packing + uploading the state. -StageLimitMinutes 0 = no limit (self-hosted runner).

  State = everything under <Root> except depot_tools and every .git directory: sources, DEPS checkouts, out\bb.
  UNVERIFIED: its compressed size (tens of GB) and whether artifact upload of that size is accepted by GitHub.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][int]$Stage,
    [string]$Tag = '159.0.8154.59',
    [string]$Root = 'C:\cr',
    [string]$StateDir = 'C:\bb-state',
    [bool]$ProprietaryCodecs = $true,
    [int]$StageLimitMinutes = 355,
    [int]$ReserveMinutes = 60
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

$engine = Split-Path -Parent $PSScriptRoot
$scripts = $PSScriptRoot
$t0 = Get-Date
if ($env:STAGE_T0) { try { $t0 = [datetime]::Parse($env:STAGE_T0).ToLocalTime() } catch { $t0 = Get-Date } }

function Set-Output([string]$name, [string]$value) {
    if ($env:GITHUB_OUTPUT) { Add-Content -Path $env:GITHUB_OUTPUT -Value ($name + '=' + $value) }
    Write-Host ("output {0}={1}" -f $name, $value)
}

function Get-RemainingBuildMinutes {
    if ($StageLimitMinutes -le 0) { return 0 }
    $elapsed = ((Get-Date) - $t0).TotalMinutes
    $left = [math]::Floor($StageLimitMinutes - $ReserveMinutes - $elapsed)
    return [int]$left
}

$src = Join-Path $Root 'src'
$resume = Test-Path -LiteralPath (Join-Path $src 'BUILD.gn')
Write-Host ("== stage {0}: tag {1}, resume={2}, codecs={3} ==" -f $Stage, $Tag, $resume, $ProprietaryCodecs)

if (-not $resume) {
    & (Join-Path $scripts 'sync.ps1') -Root $Root -Tag $Tag
    & (Join-Path $scripts 'apply-patches.ps1') -Src $src -EngineDir $engine
    if ($LASTEXITCODE -ne 0) { throw 'apply-patches.ps1 failed' }
}
else {
    & (Join-Path $scripts 'sync.ps1') -Root $Root -Tag $Tag -ToolsOnly
}

$budget = Get-RemainingBuildMinutes
if ($StageLimitMinutes -gt 0 -and $budget -lt 5) {
    Write-Host 'No time left for building in this stage (sync/restore used it up): saving state only.' -ForegroundColor Yellow
    $code = 124
}
else {
    $env:BB_SRC = $src
    # -KeepGoing 0 (ninja -k 0): one run lists EVERY failing translation unit instead of stopping at the first one.
    & (Join-Path $scripts 'build.ps1') -Src $src -TimeBoxMinutes $budget -ProprietaryCodecs $ProprietaryCodecs -KeepGoing 0
    $code = $LASTEXITCODE
}

if ($code -eq 0) {
    & (Join-Path $scripts 'package.ps1') -Src $src -NoWidevine -AllowMissing
    if ($LASTEXITCODE -ne 0) { throw 'package.ps1 failed' }
    Set-Output 'finished' 'true'
    exit 0
}

# A failed build (exit code other than 0 / 124) keeps its objects: the state is packed anyway so that a fix of the patches
# does not restart a many-hour build from zero. The stage still ends with a non-zero exit code after the state is packed.
$buildFailed = ($code -ne 124)
if ($buildFailed) {
    Write-Host ("Build failed with exit code {0}; packing the state anyway (kept as bb-failed-state-N)." -f $code) -ForegroundColor Red
}

# ---- time box reached: pack state ---------------------------------------------------------------------
$sevenZip = (Get-Command 7z -ErrorAction SilentlyContinue)
if (-not $sevenZip) {
    $cand = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
    if (Test-Path -LiteralPath $cand) { $sevenZip = $cand } else { throw '7z not found (install 7-Zip).' }
}
else { $sevenZip = $sevenZip.Source }

if (Test-Path -LiteralPath $StateDir) { Remove-Item -LiteralPath $StateDir -Recurse -Force }
New-Item -ItemType Directory -Path $StateDir | Out-Null
$leaf = Split-Path -Leaf $Root
$parent = Split-Path -Parent $Root
Write-Host ("Packing state of {0} into {1} ..." -f $Root, $StateDir)
Push-Location $parent
try {
    & $sevenZip a -t7z -mx=1 -mmt=on -v1000m '-xr!.git' ("-x!" + $leaf + '\depot_tools') (Join-Path $StateDir 'bb-state.7z') $leaf
    # 7z exit code 1 = "warning" (non-fatal, e.g. a file still locked by the compiler that was just killed); only >= 2 is an error.
    # Throwing on 1 would throw away a 5-hour stage.
    if ($LASTEXITCODE -ge 2) { throw "7z failed with exit code $LASTEXITCODE" }
    if ($LASTEXITCODE -eq 1) { Write-Host 'WARNING: 7z reported non-fatal warnings (exit code 1); continuing.' -ForegroundColor Yellow }
}
finally { Pop-Location }
$sizeGB = [math]::Round(((Get-ChildItem -LiteralPath $StateDir -File | Measure-Object -Property Length -Sum).Sum) / 1GB, 2)
Write-Host ("State size: {0} GB" -f $sizeGB)
Set-Output 'finished' 'false'
Set-Output 'state_saved' 'true'
if ($buildFailed) { exit 1 }
exit 0
