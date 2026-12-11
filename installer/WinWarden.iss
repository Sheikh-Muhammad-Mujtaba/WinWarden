; WinWarden (formerly ZeroDay Scanner) - Windows 10/11 x64 installer (Inno Setup 6.3+).
; Build through scripts\installer.ps1, which stages a deployed, validated
; release folder and passes StageDir/AppVersion/OutputDir on the command line.
;
; Design decisions (see docs/INSTALLER.md):
; - Per-machine install in Program Files (PLAN.md section 17): the app runs as
;   administrator after a UAC prompt, so its files must not be writable by
;   standard users. Setup itself asks for administrator rights through UAC.
; - Upgrades are detected (section 23): upgrade, repair (same version) or a
;   confirmed downgrade. An older per-user install is removed after consent.
; - The program always goes to Program Files\WinWarden; there is no folder page. A copy
;   found in any other folder (which standard users may be able to write to) is removed
;   with its own uninstaller after consent, and its "Start with Windows" entry is kept.
; - The MSVC runtime DLLs are deployed app-locally, so no vc_redist run is
;   needed. The Universal CRT ships with Windows 10 and 11.
; - The app creates no Task Scheduler task (PLAN.md M20 phase 2 is not built); the
;   only system entry it can create is the HKCU Run value, removed on uninstall.
; - Licence and notice files ship in {app}: THIRD-PARTY-NOTICES.md, notices\, third_party\.
; - Uninstall never removes the workspace (history, logs, quarantine vault).
;   Quarantined copies would otherwise be destroyed without user consent.

#ifndef StageDir
  #error "Pass /DStageDir=<deployed release folder>; use scripts\installer.ps1."
#endif
#ifndef AppVersion
  #define AppVersion "0.3.6"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

; AppName, AppGuid, Privileges and RunValueName are overridable only so that the upgrade
; test (scripts\test_installer_upgrade.ps1) can run without administrator rights and
; without touching a real installation.
#ifndef AppName
  #define AppName "WinWarden"
#endif
#ifndef AppGuid
  #define AppGuid "CC0C5AC4-EDDF-41F9-A0BE-37C9D505251D"
#endif
#ifndef Privileges
  #define Privileges "admin"
#endif
#ifndef RunValueName
  #define RunValueName "WinWarden"
#endif
#define AppExe "WinWarden.exe"
#define AppPublisher "Sheikh Mujtaba"
#define AppUrl "https://github.com/Sheikh-Muhammad-Mujtaba/WinWarden"
; Before v0.3.0 the product was called ZeroDay Scanner. The AppId is unchanged so that
; installs upgrade in place; the old program folder and shortcuts are removed below.
#define LegacyName "ZeroDay Scanner"

[Setup]
AppId={{{#AppGuid}}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion} (development preview)
AppPublisher={#AppPublisher}
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
AppUpdatesURL={#AppUrl}/releases
AppCopyright=Copyright (C) 2026 {#AppPublisher}
VersionInfoCompany={#AppPublisher}
VersionInfoCopyright=Copyright (C) 2026 {#AppPublisher}
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired={#Privileges}
; Always Program Files\WinWarden. A copy elsewhere is moved there (see InitializeSetup):
; the app runs as administrator, so its folder must not be writable by standard users.
UsePreviousAppDir=no
DisableDirPage=yes
; Qt 6.8 supports Windows 10 1809 (build 17763) and later, x64 only.
MinVersion=10.0.17763
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=WinWarden-Setup-{#AppVersion}-x64
SetupIconFile=..\assets\brand\winwarden.ico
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
Name: "{group}\Third-party licences and notices"; Filename: "{app}\THIRD-PARTY-NOTICES.md"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[InstallDelete]
; Remove folders written by a previous version's windeployqt so old and new Qt
; plugins never mix. Only these app-owned subfolders and top-level DLLs are removed.
Type: filesandordirs; Name: "{app}\qml"
Type: filesandordirs; Name: "{app}\platforms"
Type: filesandordirs; Name: "{app}\styles"
Type: filesandordirs; Name: "{app}\imageformats"
Type: filesandordirs; Name: "{app}\iconengines"
Type: filesandordirs; Name: "{app}\sqldrivers"
Type: filesandordirs; Name: "{app}\tls"
Type: filesandordirs; Name: "{app}\networkinformation"
Type: filesandordirs; Name: "{app}\generic"
Type: filesandordirs; Name: "{app}\qmltooling"
Type: filesandordirs; Name: "{app}\translations"
Type: files; Name: "{app}\*.dll"
; Renamed product: the ZeroDay Scanner program folder and its shortcuts. They hold only
; program files; the workspace (history, vault) is in the user's profile and is moved
; by the app on first launch.
Type: filesandordirs; Name: "{autopf}\{#LegacyName}"
Type: filesandordirs; Name: "{autoprograms}\{#LegacyName}"
Type: files; Name: "{autodesktop}\{#LegacyName}.lnk"

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppGuid}}_is1';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

var
  InstalledVersion: String;   { version found before this setup started; empty on a fresh install }
  MovedFrom: String;          { folder of a copy that was uninstalled so it could move to Program Files }
  StartupCommand: String;     { that copy's "Start with Windows" command, restored after installing }

{ Compares dotted versions numerically: -1, 0 or 1. Missing parts count as 0. }
function NextVersionPart(var S: String): Integer;
var
  P: Integer;
begin
  P := Pos('.', S);
  if P = 0 then begin
    Result := StrToIntDef(S, 0);
    S := '';
  end else begin
    Result := StrToIntDef(Copy(S, 1, P - 1), 0);
    Delete(S, 1, P);
  end;
end;

function CompareVersions(A, B: String): Integer;
var
  X, Y: Integer;
begin
  Result := 0;
  while (Result = 0) and ((A <> '') or (B <> '')) do begin
    X := NextVersionPart(A);
    Y := NextVersionPart(B);
    if X < Y then Result := -1
    else if X > Y then Result := 1;
  end;
end;

function SameFolder(A, B: String): Boolean;
begin
  Result := CompareText(RemoveBackslashUnlessRoot(A), RemoveBackslashUnlessRoot(B)) = 0;
end;

{ A copy installed outside Program Files\{#AppName} (for example D:\WinWarden, which standard users
  can usually write to) is uninstalled with its own uninstaller, so that exactly the files it
  installed are removed and only one copy remains. The workspace in the user's profile is kept. }
function MoveExistingCopy(): Boolean;
var
  PreviousDir, Uninstaller: String;
  ResultCode: Integer;
begin
  Result := True;
  if not RegQueryStringValue(HKA, UninstallKey, 'Inno Setup: App Path', PreviousDir) then exit;
  if SameFolder(PreviousDir, ExpandConstant('{autopf}\{#AppName}')) then exit;
  { The ZeroDay Scanner folder is removed by [InstallDelete]; its uninstall entry is replaced. }
  if SameFolder(PreviousDir, ExpandConstant('{autopf}\{#LegacyName}')) then exit;
  if not WizardSilent() then
    if MsgBox('{#AppName} ' + InstalledVersion + ' is installed in:' + #13#10 + PreviousDir + #13#10 + #13#10 +
              '{#AppName} runs as administrator, so it must be installed in a folder that standard users ' +
              'cannot change. Setup will remove that copy and install {#AppVersion} in:' + #13#10 +
              ExpandConstant('{autopf}\{#AppName}') + #13#10 + #13#10 +
              'Your settings, scan history, logs and quarantine vault are kept.' + #13#10 + #13#10 +
              'Continue?', mbConfirmation, MB_YESNO) <> IDYES then begin
      Result := False;
      exit;
    end;
  if not RegQueryStringValue(HKA, UninstallKey, 'UninstallString', Uninstaller) then begin
    MsgBox('The copy in ' + PreviousDir + ' has no uninstaller entry. Remove it from Settings > Apps, ' +
           'then run this setup again.', mbError, MB_OK);
    Result := False;
    exit;
  end;
  { Its uninstaller deletes the startup value; keep it so it can point at the new copy. }
  if not RegQueryStringValue(HKCU, RunKey, '{#RunValueName}', StartupCommand) then StartupCommand := '';
  Log('Moving ' + InstalledVersion + ' from ' + PreviousDir + ' to Program Files');
  if not Exec(RemoveQuotes(Uninstaller), '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE,
              ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) or
     RegValueExists(HKA, UninstallKey, 'Inno Setup: App Path') then begin
    MsgBox('The copy in ' + PreviousDir + ' could not be removed (code ' + IntToStr(ResultCode) + '). ' +
           'Close {#AppName} and remove it from Settings > Apps, then run this setup again.', mbError, MB_OK);
    Result := False;
    exit;
  end;
  MovedFrom := PreviousDir;
end;

function InitializeSetup(): Boolean;
var
  PerUserUninstall: String;
  ResultCode, Order: Integer;
begin
  Result := True;
  { Older per-user install (before administrator mode): offer to remove it first. }
  if IsAdminInstallMode() and RegQueryStringValue(HKCU, UninstallKey, 'UninstallString', PerUserUninstall) then begin
    if MsgBox('An earlier per-user copy of {#AppName} is installed. Administrator mode needs a ' +
              'copy in Program Files, so the per-user copy will be uninstalled first.' + #13#10 + #13#10 +
              'Your workspace (history, logs and quarantine vault) is kept.' + #13#10 + #13#10 +
              'Continue?', mbConfirmation, MB_YESNO) <> IDYES then begin
      Result := False;
      exit;
    end;
    if not Exec(RemoveQuotes(PerUserUninstall), '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE,
                ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then begin
      MsgBox('The per-user copy could not be uninstalled (code ' + IntToStr(ResultCode) + '). ' +
             'Remove it from Settings > Apps, then run this setup again.', mbError, MB_OK);
      Result := False;
      exit;
    end;
  end;
  if RegQueryStringValue(HKA, UninstallKey, 'DisplayVersion', InstalledVersion) then begin
    Order := CompareVersions(InstalledVersion, '{#AppVersion}');
    if Order > 0 then
      Result := MsgBox('A newer version (' + InstalledVersion + ') is already installed. Installing {#AppVersion} ' +
                       'would downgrade it. Your workspace is kept, but a newer database cannot be opened by an ' +
                       'older version.' + #13#10 + #13#10 + 'Downgrade anyway?', mbConfirmation, MB_YESNO) = IDYES
    else if (Order = 0) and not WizardSilent() then
      Result := MsgBox('{#AppName} {#AppVersion} is already installed. Repair it by reinstalling the same version?',
                       mbConfirmation, MB_YESNO) = IDYES
    else
      Log('Upgrading ' + InstalledVersion + ' to {#AppVersion}');
    if Result then Result := MoveExistingCopy();
  end;
end;

{ Tells the user on the first page that an installed copy was found and what will happen to it. }
procedure InitializeWizard();
begin
  if InstalledVersion = '' then exit;
  if MovedFrom <> '' then
    WizardForm.WelcomeLabel2.Caption := '{#AppName} ' + InstalledVersion + ' was removed from ' + MovedFrom +
      '. Setup will install {#AppVersion} in ' + ExpandConstant('{autopf}\{#AppName}') + '.' + #13#10 + #13#10 +
      'Your settings, scan history, logs and quarantine vault are kept.' + #13#10 + #13#10 +
      'Click Next to continue.'
  else
    WizardForm.WelcomeLabel2.Caption := '{#AppName} ' + InstalledVersion + ' is installed. Setup will update it to ' +
      '{#AppVersion} in the same folder.' + #13#10 + #13#10 +
      'Your settings, scan history, logs and quarantine vault are kept. If {#AppName} is open, ' +
      'Setup will ask to close it.' + #13#10 + #13#10 + 'Click Next to continue.';
end;

{ Points a kept "Start with Windows" entry at the new copy, with the same arguments. }
procedure CurStepChanged(CurStep: TSetupStep);
var
  Arguments: String;
  Quote: Integer;
begin
  if (CurStep <> ssPostInstall) or (StartupCommand = '') then exit;
  Arguments := '';
  if Copy(StartupCommand, 1, 1) = '"' then begin
    Quote := Pos('"', Copy(StartupCommand, 2, Length(StartupCommand)));
    if Quote > 0 then Arguments := Trim(Copy(StartupCommand, Quote + 2, Length(StartupCommand)));
  end;
  if RegWriteStringValue(HKCU, RunKey, '{#RunValueName}',
                         '"' + ExpandConstant('{app}\{#AppExe}') + '" ' + Arguments) then
    Log('Startup entry now points at ' + ExpandConstant('{app}'))
  else
    Log('Startup entry could not be restored; turn it on again in Settings');
end;

function WorkspacePath(): String;
begin
  Result := ExpandConstant('{localappdata}\WinWarden\WinWarden');
end;

{ "Start with Windows" (Settings) writes one per-user Run value. Remove it on uninstall so no entry
  points at a deleted program. This reaches the account that runs the uninstaller; another account's
  value would only start nothing (the file is gone) and can be removed from that account's Settings. }
procedure RemoveStartupEntry();
begin
  RegDeleteValue(HKCU, RunKey, '{#RunValueName}');
  { The value name used before the rename, in case the app was never opened after upgrading. }
  if '{#RunValueName}' = 'WinWarden' then RegDeleteValue(HKCU, RunKey, 'ZeroDayScanner');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then RemoveStartupEntry();
  if (CurUninstallStep = usPostUninstall) and DirExists(WorkspacePath()) and not UninstallSilent() then
    MsgBox('WinWarden was removed. Your workspace was kept:' + #13#10 + #13#10 +
      WorkspacePath() + #13#10 + #13#10 +
      'It contains scan history, logs and any quarantine vault. Vault copies are ' +
      'encrypted for this Windows account. Restore anything you need before ' +
      'deleting that folder yourself.', mbInformation, MB_OK);
end;
