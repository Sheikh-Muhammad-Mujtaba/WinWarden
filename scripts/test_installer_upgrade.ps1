[CmdletBinding()]
param(
    # Keep the temporary folder for inspection instead of deleting it.
    [switch]$Keep
)
# Upgrade test for installer\WinWarden.iss without administrator rights.
# Builds throwaway installers from the real script with a separate name, AppId and
# startup value, per-user (PrivilegesRequired=lowest) and from a dummy payload, so a
# real WinWarden installation and its startup entry are never touched.
# Checks: a copy outside the default folder is moved and its startup entry kept,
# an upgrade in place keeps the folder, a silent repair works, uninstall is clean.
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$script = Join-Path $projectRoot 'installer\WinWarden.iss'
$iscc = @(
    (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
    (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe')
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 was not found.' }

$name = 'WinWarden Upgrade Test'
$guid = '7D3F6B1E-2C4A-4E8B-9F10-5A6B7C8D9E0F'
$runValue = 'WinWardenUpgradeTest'
$uninstallKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{$guid}_is1"
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$defaultDir = Join-Path $env:LOCALAPPDATA "Programs\$name"
$work = Join-Path ([IO.Path]::GetTempPath()) ('winwarden-installer-test-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $work 'stage'
$customDir = Join-Path $work 'custom location'
$failures = [Collections.Generic.List[string]]::new()

function Assert-True([bool]$condition, [string]$label) {
    if ($condition) { Write-Output "PASS $label" } else { Write-Output "FAIL $label"; $failures.Add($label) }
}

function Build-Setup([string]$version) {
    $out = & $iscc /Q "/DStageDir=$stage" "/DAppVersion=$version" "/DOutputDir=$work" "/DAppName=$name" `
        "/DAppGuid=$guid" '/DPrivileges=lowest' "/DRunValueName=$runValue" $script 2>&1
    if ($LASTEXITCODE -ne 0) { throw "ISCC failed for $version`n$($out -join "`n")" }
    $exe = Join-Path $work "WinWarden-Setup-$version-x64.exe"
    if (-not (Test-Path -LiteralPath $exe)) { throw "Setup $version was not produced" }
    return $exe
}

function Invoke-Setup([string]$exe, [string[]]$extra) {
    $log = Join-Path $work ("setup-" + [IO.Path]::GetFileNameWithoutExtension($exe) + "-" + [guid]::NewGuid().ToString('N').Substring(0, 6) + '.log')
    $arguments = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/NOICONS', '/TASKS=""', "/LOG=`"$log`"") + $extra
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -Wait -PassThru
    return @{ Code = $process.ExitCode; Log = $log }
}

function Installed() {
    if (-not (Test-Path $uninstallKey)) { return $null }
    return Get-ItemProperty $uninstallKey
}

if (Test-Path $uninstallKey) { throw "A previous test install is still registered: $uninstallKey" }
try {
    New-Item -ItemType Directory -Force $stage | Out-Null
    Set-Content -LiteralPath (Join-Path $stage 'WinWarden.exe') -Value 'dummy payload, never run' -Encoding ascii
    Set-Content -LiteralPath (Join-Path $stage 'START-HERE.txt') -Value 'test' -Encoding ascii
    Set-Content -LiteralPath (Join-Path $stage 'THIRD-PARTY-NOTICES.md') -Value 'test' -Encoding ascii
    $v1 = Build-Setup '0.0.1'; $v2 = Build-Setup '0.0.2'; $v3 = Build-Setup '0.0.3'

    # 1. An old copy in another folder (like D:\WinWarden) with "Start with Windows" on.
    #    /DIR is honoured although the folder page is hidden, as an older setup allowed it.
    $r = Invoke-Setup $v1 @("/DIR=`"$customDir`"")
    Assert-True ($r.Code -eq 0 -and (Installed).'Inno Setup: App Path' -eq $customDir) '0.0.1 installed in a custom folder'
    # Fresh accounts (such as CI runners) may not have the Run key yet.
    if (-not (Test-Path $runKey)) { New-Item -Path $runKey | Out-Null }
    Set-ItemProperty $runKey -Name $runValue -Value "`"$customDir\WinWarden.exe`" --background --no-elevate"

    # 2. The new setup finds it, removes that copy and installs in the default folder.
    $r = Invoke-Setup $v2 @()
    $info = Installed
    Assert-True ($r.Code -eq 0) '0.0.2 setup succeeded'
    Assert-True ($info.DisplayVersion -eq '0.0.2') 'Registered version is 0.0.2'
    Assert-True ($info.'Inno Setup: App Path' -eq $defaultDir) 'Moved to the default folder'
    Assert-True (Test-Path -LiteralPath "$defaultDir\WinWarden.exe") 'Program file present in the default folder'
    Assert-True (-not (Test-Path -LiteralPath "$customDir\WinWarden.exe")) 'Old copy removed from the custom folder'
    $startup = (Get-ItemProperty $runKey -Name $runValue -ErrorAction SilentlyContinue).$runValue
    Assert-True ($startup -eq "`"$defaultDir\WinWarden.exe`" --background --no-elevate") 'Startup entry kept and pointed at the new copy'
    Assert-True ((Get-Content -LiteralPath $r.Log -Raw) -match 'Moving 0\.0\.1 from') 'Setup log records the move'

    # 3. Upgrade in place: same folder, new version, startup entry untouched.
    $r = Invoke-Setup $v3 @()
    $info = Installed
    Assert-True ($r.Code -eq 0 -and $info.DisplayVersion -eq '0.0.3') 'Upgraded in place to 0.0.3'
    Assert-True ($info.'Inno Setup: App Path' -eq $defaultDir) 'Upgrade kept the same folder'
    Assert-True ((Get-Content -LiteralPath $r.Log -Raw) -match 'Upgrading 0\.0\.2 to 0\.0\.3') 'Setup log records the upgrade'
    Assert-True ((Get-ItemProperty $runKey -Name $runValue -ErrorAction SilentlyContinue).$runValue -eq $startup) 'Startup entry unchanged by an in-place upgrade'

    # 4. Same version again (silent repair) succeeds in the same folder.
    $r = Invoke-Setup $v3 @()
    Assert-True ($r.Code -eq 0 -and (Installed).'Inno Setup: App Path' -eq $defaultDir) 'Silent repair of 0.0.3'

    # 5. Uninstall removes the program, its registration and its startup entry.
    $uninstaller = (Installed).UninstallString.Trim('"')
    Start-Process -FilePath $uninstaller -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait | Out-Null
    Start-Sleep -Seconds 2
    Assert-True (-not (Test-Path $uninstallKey)) 'Uninstall removed the registration'
    Assert-True (-not (Test-Path -LiteralPath "$defaultDir\WinWarden.exe")) 'Uninstall removed the program file'
    Assert-True ($null -eq (Get-ItemProperty $runKey -Name $runValue -ErrorAction SilentlyContinue)) 'Uninstall removed the startup entry'
} finally {
    # Leave nothing behind, even after a failure.
    if (Test-Path $uninstallKey) {
        $u = (Get-ItemProperty $uninstallKey).UninstallString.Trim('"')
        if ($u -and (Test-Path -LiteralPath $u)) { Start-Process $u -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES' -Wait | Out-Null }
    }
    Remove-ItemProperty $runKey -Name $runValue -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $defaultDir) { Remove-Item -LiteralPath $defaultDir -Recurse -Force -ErrorAction SilentlyContinue }
    if (-not $Keep) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
if ($failures.Count) { throw "$($failures.Count) installer upgrade check(s) failed" }
Write-Output 'Installer upgrade test passed.'
