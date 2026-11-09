[CmdletBinding()]
param(
    [ValidateSet('core-debug', 'desktop-release')]
    [string]$Preset = 'core-debug',
    [string]$QtRoot,
    [switch]$SkipDeploy,
    # Optional CTest -R regex, e.g. 'core|backend|responsive_qml_layout$' for a quick run.
    [string]$TestFilter
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer/vswhere was not found.' }
# VsDevCmd.bat invokes vswhere.exe by name; make it resolvable for this process only.
$env:PATH = (Split-Path -Parent $vswhere) + ';' + $env:PATH
$vsInstall = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) { throw 'An installed MSVC x64 toolchain is required.' }
$developerCommand = Join-Path $vsInstall 'Common7\Tools\VsDevCmd.bat'
# Import the compiler environment into this script process only. No persistent PATH edits.
$command = '"{0}" -arch=x64 -host_arch=x64 >nul && set' -f $developerCommand
$environmentLines = & $env:ComSpec /d /s /c $command
if ($LASTEXITCODE -ne 0) { throw 'Cannot initialize the Visual C++ build environment.' }
foreach ($line in $environmentLines) {
    if ($line -match '^([^=]+)=(.*)$') {
        [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}
$cmake = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
$ninja = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
if (-not (Test-Path -LiteralPath $cmake)) { throw 'Install the Visual Studio CMake tools component.' }
if (-not (Test-Path -LiteralPath $ninja)) { throw 'The Visual Studio Ninja tool was not found.' }
$configureArgs = @('--preset', $Preset, "-DCMAKE_MAKE_PROGRAM=$ninja")
if ($Preset -eq 'desktop-release') {
    if (-not $QtRoot) { throw 'Supply -QtRoot with the prebuilt Qt MSVC kit directory. Qt is not installed by this script.' }
    $qtConfig = Join-Path $QtRoot 'lib\cmake\Qt6\Qt6Config.cmake'
    if (-not (Test-Path -LiteralPath $qtConfig)) { throw "No Qt6Config.cmake under $QtRoot" }
    $configureArgs += "-DCMAKE_PREFIX_PATH=$QtRoot"
}
Push-Location -LiteralPath $projectRoot
try {
    & $cmake @configureArgs
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    & $cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }
    $ctestArgs = @('--preset', $Preset)
    if ($TestFilter) { $ctestArgs += @('-R', $TestFilter) }
    & $ctest @ctestArgs
    if ($LASTEXITCODE -ne 0) { throw 'Project tests failed; see CTest output.' }
    if ($Preset -eq 'desktop-release' -and -not $SkipDeploy) {
        $deployTool = Join-Path $QtRoot 'bin\windeployqt.exe'
        if (-not (Test-Path -LiteralPath $deployTool)) { throw "windeployqt was not found under $QtRoot" }
        $executable = Join-Path $projectRoot 'build\desktop-release\zeroday_scanner.exe'
        if (-not (Test-Path -LiteralPath $executable)) { throw "Expected GUI executable was not created: $executable" }
        $qmlRoot = Join-Path $projectRoot 'qml'
        & $deployTool --release --compiler-runtime --qmldir $qmlRoot $executable
        if ($LASTEXITCODE -ne 0) { throw 'Qt runtime deployment failed.' }
    }
} finally {
    Pop-Location
}
