[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.8.3\msvc2022_64',
    # Default: the version in CMakeLists.txt.
    [string]$AppVersion,
    # Reuse an existing staged folder from scripts\package.ps1 instead of rebuilding.
    [string]$StageDir,
    [switch]$SkipBuild
)
# Builds the Windows 10/11 x64 setup executable with Inno Setup 6.
# Flow: build + tests (build.ps1) -> clean deployed folder (package.ps1) -> ISCC.
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not $AppVersion) {
    $cmakeText = Get-Content -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt') -Raw
    if ($cmakeText -notmatch 'project\(ZeroDayScanner\s+VERSION\s+(\d+\.\d+\.\d+)') {
        throw 'Could not read the project version from CMakeLists.txt.'
    }
    $AppVersion = $Matches[1]
}

$isccCandidates = @(
    (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
    (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe')
)
$iscc = $isccCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $iscc) {
    throw 'Inno Setup 6 was not found. Install it (winget install JRSoftware.InnoSetup) and retry.'
}

if (-not $StageDir) {
    $packageArgs = @{ QtRoot = $QtRoot }
    if ($SkipBuild) { $packageArgs.SkipBuild = $true }
    $packageOutput = & (Join-Path $PSScriptRoot 'package.ps1') @packageArgs
    $packageOutput | Write-Output
    $stageLine = $packageOutput | Where-Object { $_ -is [string] -and $_ -like 'Portable development folder: *' } |
        Select-Object -Last 1
    if (-not $stageLine) { throw 'package.ps1 did not report a staged folder.' }
    $StageDir = $stageLine.Substring('Portable development folder: '.Length)
}
$StageDir = (Resolve-Path -LiteralPath $StageDir).Path
if (-not (Test-Path -LiteralPath (Join-Path $StageDir 'zeroday_scanner.exe'))) {
    throw "No zeroday_scanner.exe in $StageDir"
}
if (-not (Test-Path -LiteralPath (Join-Path $StageDir 'vcruntime140.dll'))) {
    throw "The staged folder lacks the app-local MSVC runtime: $StageDir"
}

$outputDir = Join-Path $projectRoot 'dist'
$script = Join-Path $projectRoot 'installer\ZeroDayScanner.iss'
& $iscc "/DStageDir=$StageDir" "/DAppVersion=$AppVersion" "/DOutputDir=$outputDir" $script
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup compilation failed.' }

$setup = Join-Path $outputDir "ZeroDayScanner-Setup-$AppVersion-x64.exe"
if (-not (Test-Path -LiteralPath $setup)) { throw "Expected setup was not created: $setup" }
$hash = (Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $(Split-Path -Leaf $setup)" | Set-Content -LiteralPath "$setup.sha256" -Encoding ascii
Write-Output "Setup: $setup"
Write-Output "SHA-256: $hash"
