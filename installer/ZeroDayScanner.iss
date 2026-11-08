; ZeroDay Scanner - Windows 10/11 x64 installer (Inno Setup 6.3+).
; Build through scripts\installer.ps1, which stages a deployed, validated
; release folder and passes StageDir/AppVersion/OutputDir on the command line.
;
; Design decisions (see docs/INSTALLER.md):
; - Per-user install by default: no administrator prompt and no silent
;   elevation. "Install for all users" is offered and then asks for consent.
; - The MSVC runtime DLLs are deployed app-locally, so no vc_redist run is
;   needed. The Universal CRT ships with Windows 10 and 11.
; - Uninstall never removes the workspace (history, logs, quarantine vault).
;   Quarantined copies would otherwise be destroyed without user consent.

#ifndef StageDir
  #error "Pass /DStageDir=<deployed release folder>; use scripts\installer.ps1."
#endif
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

#define AppName "ZeroDay Scanner"
#define AppExe "zeroday_scanner.exe"
#define AppPublisher "ZeroDay Scanner project"

[Setup]
AppId={{CC0C5AC4-EDDF-41F9-A0BE-37C9D505251D}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion} (development preview)
AppPublisher={#AppPublisher}
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
; Qt 6.8 supports Windows 10 1809 (build 17763) and later, x64 only.
MinVersion=10.0.17763
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=ZeroDayScanner-Setup-{#AppVersion}-x64
SetupIconFile=..\assets\brand\zeroday.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
InfoBeforeFile=INSTALL-NOTES.txt
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
; The staged folder is produced by scripts\package.ps1 and already holds the
; Qt runtime, app-local MSVC runtime, notices, docs and SHA-256 manifest.
Source: "{#StageDir}\*"; DestDir: "{app}"; Excludes: "vc_redist.x64.exe"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"; Comment: "Read-only file inventory and local review"
Name: "{group}\{#AppName} (compatibility graphics)"; Filename: "{app}\{#AppExe}"; Parameters: "--software-renderer"; Comment: "Use if the window stays blank on older GPUs or virtual machines"
Name: "{group}\Read me first"; Filename: "{app}\START-HERE.txt"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
function WorkspacePath(): String;
begin
  Result := ExpandConstant('{localappdata}\ZeroDayScanner\ZeroDayScanner');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usPostUninstall) and DirExists(WorkspacePath()) and not UninstallSilent() then
    MsgBox('ZeroDay Scanner was removed. Your workspace was kept:' + #13#10 + #13#10 +
      WorkspacePath() + #13#10 + #13#10 +
      'It contains scan history, logs and any quarantine vault. Vault copies are ' +
      'encrypted for this Windows account. Restore anything you need before ' +
      'deleting that folder yourself.', mbInformation, MB_OK);
end;
