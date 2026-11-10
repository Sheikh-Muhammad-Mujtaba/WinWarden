[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.8.3\msvc2022_64',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Preset desktop-release -QtRoot $QtRoot
    if ($LASTEXITCODE -ne 0) { throw 'Build/validation failed; packaging stopped.' }
}
$buildRoot = Join-Path $projectRoot 'build\desktop-release'
# The version comes from project(... VERSION x.y.z) in CMakeLists.txt, never from a copy here.
$cmakeText = Get-Content -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt') -Raw
if ($cmakeText -notmatch 'project\(ZeroDayScanner\s+VERSION\s+(\d+\.\d+\.\d+)') {
    throw 'Could not read the project version from CMakeLists.txt.'
}
$appVersion = $Matches[1]
$name = "ZeroDayScanner-$appVersion-dev-windows-x64-" + (Get-Date -Format 'yyyyMMdd-HHmmss')
$distRoot = Join-Path $projectRoot 'dist'
$stage = Join-Path $distRoot $name
if (Test-Path -LiteralPath $stage) { throw "Package output already exists: $stage" }
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item -LiteralPath (Join-Path $buildRoot 'zeroday_scanner.exe') -Destination $stage
if (Test-Path -LiteralPath (Join-Path $buildRoot 'yara_x_capi.dll')) {
    Copy-Item -LiteralPath (Join-Path $buildRoot 'yara_x_capi.dll') -Destination $stage
}
$deploy = Join-Path $QtRoot 'bin\windeployqt.exe'
& $deploy --release --no-compiler-runtime --qmldir (Join-Path $projectRoot 'qml') (Join-Path $stage 'zeroday_scanner.exe')
if ($LASTEXITCODE -ne 0) { throw 'Clean-folder Qt deployment failed.' }
# The app only uses the SQLite driver. windeployqt also copies the ODBC, PostgreSQL and
# Mimer drivers, which need client libraries this package does not ship; remove them.
Get-ChildItem -LiteralPath (Join-Path $stage 'sqldrivers') -Filter '*.dll' |
    Where-Object { $_.Name -ne 'qsqlite.dll' } | Remove-Item
if (-not (Test-Path -LiteralPath (Join-Path $stage 'sqldrivers\qsqlite.dll'))) {
    throw 'The SQLite Qt driver is missing from the staged folder.'
}
# App-local MSVC runtime: Microsoft's redistributable DLLs from the same Visual
# Studio installation that compiled the app. This lets a per-user install run
# without vc_redist or administrator rights. The UCRT is part of Windows 10/11.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsInstall = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$crtFolder = Get-ChildItem -Path (Join-Path $vsInstall 'VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT') -Directory |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $crtFolder) { throw 'MSVC x64 CRT redistributable folder was not found under Visual Studio.' }
Get-ChildItem -LiteralPath $crtFolder.FullName -Filter '*.dll' | Copy-Item -Destination $stage
Write-Output "App-local MSVC runtime: $($crtFolder.FullName)"
Copy-Item -LiteralPath (Join-Path $projectRoot 'docs'), (Join-Path $projectRoot 'third_party') -Destination $stage -Recurse
$notices = Join-Path $stage 'notices'
New-Item -ItemType Directory -Path $notices | Out-Null
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\indicators\LICENSE.md') -Destination (Join-Path $notices 'INDICATORS.md')
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\map\NOTICE.md') -Destination (Join-Path $notices 'MAP.md')
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\fonts\OFL.txt') -Destination (Join-Path $notices 'IBM-PLEX-OFL.txt')
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\icons\LICENSE') -Destination (Join-Path $notices 'LUCIDE-ISC.txt')
Copy-Item -LiteralPath (Join-Path $projectRoot 'CHANGELOG-UI.md') -Destination $stage
# Top-level notice files: the licence inventory and the project documents users should see.
Copy-Item -LiteralPath (Join-Path $projectRoot 'docs\THIRD_PARTY.md') -Destination (Join-Path $stage 'THIRD-PARTY-NOTICES.md')
Copy-Item -LiteralPath (Join-Path $projectRoot 'CHANGELOG.md') -Destination $stage
Copy-Item -LiteralPath (Join-Path $QtRoot 'sbom') -Destination (Join-Path $notices 'Qt-SBOM') -Recurse
@'
ZeroDay Scanner - Windows 10 (1809+) / Windows 11 x64 development preview

Open zeroday_scanner.exe. Keep this folder intact: Qt requires its DLLs,
plugins and qml directories. The Microsoft C++ runtime DLLs are bundled
app-locally, so no separate runtime installation is required.
If the window stays blank on an older GPU or a virtual machine, start it with
zeroday_scanner.exe --software-renderer.

No scan starts automatically. Select a local folder or drive in Overview.
Use Additional checks for registry, browser, host/DNS or optional research patterns.
Network snapshots are passive and require Refresh. Import offline geolocation
data to show matched observed endpoints on a map.

This unsigned development build uses local SQLite metadata. Quarantine data is
protected by this Windows user's DPAPI keys; preserve the account for recovery.
Restore writes a new destination with restricted permissions and keeps the vault.
Do not move or erase app data to clear history; use the application's controls.

Licences and notices: THIRD-PARTY-NOTICES.md and the notices folder.
See docs/UPSTREAM_PARITY.md and docs/VERIFICATION.md for tested scope and gaps.
This is not a production-certified antivirus. This local test bundle is not a
signed installer or a completed public-release licensing review. Qt component
SBOMs and dependency notices are included; Qt 6.8.3 sources and license terms:
https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/
https://www.qt.io/development/open-source-lgpl-obligations

For a short isolated startup check, run zeroday_scanner.exe --smoke-test.
It uses a disposable database and exits after rendering; no target scan runs.
'@ | Set-Content -LiteralPath (Join-Path $stage 'START-HERE.txt') -Encoding utf8
$files = Get-ChildItem -LiteralPath $stage -File -Recurse
$manifest = foreach ($file in $files) {
    [ordered]@{ path = $file.FullName.Substring($stage.Length + 1); bytes = $file.Length; sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
}
$manifest | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $stage 'manifest-sha256.json') -Encoding utf8
$zip = Join-Path $distRoot ($name + '.zip')
Compress-Archive -LiteralPath $stage -DestinationPath $zip -CompressionLevel Optimal
Write-Output "Version (from CMakeLists.txt): $appVersion"
Write-Output "Portable development folder: $stage"
Write-Output "Archive: $zip"
Get-FileHash -LiteralPath $zip -Algorithm SHA256
