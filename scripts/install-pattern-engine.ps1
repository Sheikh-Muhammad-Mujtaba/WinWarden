[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$dependencyRoot = Join-Path $projectRoot 'dependencies\yara-x'
$kit = Join-Path $dependencyRoot '1.21.0'
$archive = Join-Path $dependencyRoot 'capi.zip'
$digest = 'F84B84113B43A1F3A0846395F90D099BF217E8ED2808712A7BE66CE2A6AE7C2C'
$dllDigest = '8566A23D8DF2BD76570CAF36E5587E8BC8A1E6B32F84CF88F59D2B753BB8E4AB'
if (Test-Path -LiteralPath $kit) {
    $dll = Join-Path $kit 'yara_x_capi.dll'
    if ((Test-Path -LiteralPath $dll) -and (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash -eq $dllDigest) {
        Write-Output 'Pinned YARA-X 1.21.0 already installed.'
        return
    }
    throw "An incomplete or different kit exists at $kit. Inspect it before replacing it."
}
New-Item -ItemType Directory -Force -Path $dependencyRoot | Out-Null
Invoke-WebRequest 'https://github.com/VirusTotal/yara-x/releases/download/v1.21.0/yara-x-capi-v1.21.0-x86_64-pc-windows-msvc.zip' -OutFile $archive
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $digest) { throw 'Official release checksum mismatch; nothing extracted.' }
Expand-Archive -LiteralPath $archive -DestinationPath $kit
if ((Get-FileHash -LiteralPath (Join-Path $kit 'yara_x_capi.dll') -Algorithm SHA256).Hash -ne $dllDigest) { throw 'Extracted DLL checksum mismatch.' }
Write-Output 'Installed pinned C API kit. Rebuild the desktop app to enable optional pattern checks.'
