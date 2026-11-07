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
$name = 'ZeroDayScanner-0.1.0-dev-windows-x64-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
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
$runtimeInstaller = Join-Path $buildRoot 'vc_redist.x64.exe'
if (-not (Test-Path -LiteralPath $runtimeInstaller)) { throw 'Build with runtime deployment first; vc_redist.x64.exe is required.' }
Copy-Item -LiteralPath $runtimeInstaller -Destination $stage
Copy-Item -LiteralPath (Join-Path $projectRoot 'docs'), (Join-Path $projectRoot 'third_party') -Destination $stage -Recurse
$notices = Join-Path $stage 'notices'
New-Item -ItemType Directory -Path $notices | Out-Null
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\indicators\LICENSE.md') -Destination (Join-Path $notices 'INDICATORS.md')
Copy-Item -LiteralPath (Join-Path $projectRoot 'assets\map\NOTICE.md') -Destination (Join-Path $notices 'MAP.md')
Copy-Item -LiteralPath (Join-Path $QtRoot 'sbom') -Destination (Join-Path $notices 'Qt-SBOM') -Recurse
@'
ZeroDay Scanner — Windows x64 development preview

Open zeroday_scanner.exe. Keep this folder intact: Qt requires its DLLs,
plugins and qml directories. If Windows reports a missing MSVC runtime,
run the bundled official vc_redist.x64.exe installer, then open the app again.

No scan starts automatically. Select a local folder or drive in Overview.
Use Indicator checks for registry, browser, host/DNS or optional research patterns.
Network snapshots are passive and require Refresh. Import offline geolocation
data to show matched observed endpoints on a map.

This unsigned development build uses local SQLite metadata. Quarantine data is
protected by this Windows user's DPAPI keys; preserve the account for recovery.
Restore writes a new destination with restricted permissions and keeps the vault.
Do not move or erase app data to clear history; use the application's controls.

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
Write-Output "Portable development folder: $stage"
Write-Output "Archive: $zip"
Get-FileHash -LiteralPath $zip -Algorithm SHA256
