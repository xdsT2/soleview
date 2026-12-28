# Build and run only the non-installing UI harness, never the shipping executable.
[CmdletBinding()]
param(
    [string]$MakeNsis = "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
    [string]$Output = (Join-Path $PSScriptRoot '..\..\build\installer-check')
)
$ErrorActionPreference = 'Stop'
$null = New-Item -ItemType Directory -Force -Path $Output
$Output = (Resolve-Path -LiteralPath $Output).Path
$source = Join-Path $PSScriptRoot 'preview.nsi'
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\..\CMakeLists.txt') -Raw
if ($manifest -notmatch 'project\(SoleView VERSION ([0-9.]+) ') { throw 'Project version missing' }
$version = $Matches[1]
function Test-SoleViewSetupPage {
    param([string]$Case, [string]$Mode, [string[]]$Options, [string[]]$Flags)
    $binary = Join-Path $Output "SoleView-UI-$Case.exe"
    $defines = @("/DOUTFILE=$binary", "/DAPPVERSION=$version", "/DEXPECT_MODE=$Mode") + $Options
    & $MakeNsis /WX /V2 @defines $source
    if ($LASTEXITCODE) { throw "NSIS ($Case) failed with $LASTEXITCODE" }
    # Native NSIS /D arguments must be unquoted, even for paths with spaces, and come last.
    $start = [Diagnostics.ProcessStartInfo]::new($binary, (@('/S') + $Flags -join ' '))
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WindowStyle = 'Hidden'
    $start.EnvironmentVariables['TEMP'] = $Output
    $start.EnvironmentVariables['TMP'] = $Output
    $result = [Diagnostics.Process]::Start($start)
    if (-not $result.WaitForExit(15000)) { throw "Preview timeout ($Case)" }
    if ($result.ExitCode) { throw "Setup check ($Case) failed with $($result.ExitCode)" }
    Write-Output "PASS $Case"
}

Test-SoleViewSetupPage 'fresh' 'new' @() @()
Test-SoleViewSetupPage 'existing' 'upgrade' @('/DPREVIOUS_VERSION=0.0.1','/DEXPECT_DIR=C:\Example\SoleView') @()
Test-SoleViewSetupPage 'repair' 'repair' @("/DPREVIOUS_VERSION=$version") @()
Test-SoleViewSetupPage 'older' 'downgrade' @('/DPREVIOUS_VERSION=99.0.0') @()
Test-SoleViewSetupPage 'missing' 'new' @('/DMISSING_PANO','/DMISSING_LIVE') @('/.pano')
Test-SoleViewSetupPage 'beta' 'upgrade' @('/DBETA_CHANNEL','/DPREVIOUS_VERSION=0.0.1','/DEXPECT_DIR=C:\Example\SoleView Beta') @()
Test-SoleViewSetupPage 'override' 'upgrade' @('/DPREVIOUS_VERSION=0.0.1','/DEXPECT_DIR=C:\QA Preview\Custom') @('/D=C:\QA Preview\Custom')
