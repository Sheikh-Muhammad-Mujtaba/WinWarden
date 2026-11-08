# Windows installer

`scripts/installer.ps1` produces `dist/ZeroDayScanner-Setup-<version>-x64.exe`,
a single shareable Inno Setup 6 executable for Windows 10 1809+ and Windows 11
(x64), plus a `.sha256` file next to it.

```powershell
winget install --id JRSoftware.InnoSetup -e --scope user   # one-time, ~6 MB
./scripts/installer.ps1                                     # build + tests + package + setup
./scripts/installer.ps1 -SkipBuild                          # package existing build
./scripts/installer.ps1 -StageDir dist\<staged-folder>      # reuse a staged folder
```

## What the setup does

| Item | Behavior |
|---|---|
| Install scope | Current user by default (`%LOCALAPPDATA%\Programs\ZeroDay Scanner`), no UAC prompt. The first page offers "all users" (`Program Files`), which asks for consent. No silent elevation. |
| OS check | Refuses Windows older than 10.0.17763 (Qt 6.8 minimum) and non-x64 systems. Windows 11 on ARM64 runs x64 emulation (`x64compatible`); not tested. |
| Runtime | Qt 6.8.3 runtime from `windeployqt`, plus app-local MSVC 14.x runtime DLLs from the Visual Studio redistributable folder. The Universal CRT is part of Windows 10/11. No `vc_redist` run. |
| Shortcuts | Start menu: app, compatibility graphics (`--software-renderer`), read-me, uninstall. Desktop shortcut is selected by default and can be cleared. |
| Upgrade | Fixed `AppId`; installing a newer setup over an existing one upgrades in place. Restart Manager asks to close a running instance. |
| Uninstall | Settings > Apps or the Start-menu entry. Program files are removed. The workspace `%LOCALAPPDATA%\ZeroDayScanner\ZeroDayScanner` (history, logs, quarantine vault) is kept and its location is shown, because deleting it would destroy quarantined copies without consent. |
| Silent | Standard Inno switches, e.g. `/VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER`. |

## Trade-offs and limits

- App-local MSVC DLLs are not serviced by Windows Update. Rebuild and redistribute
  the setup to pick up runtime fixes.
- The setup and the executable are **not code-signed**. SmartScreen will show
  "Windows protected your PC" on other machines until a code-signing certificate
  is used (`SignTool` in the Inno script). Do not describe the build as signed.
- `--software-renderer` uses Qt Quick's software scene graph for GPUs, remote
  sessions or VMs without working Direct3D 11. It is opt-in; layout tests run
  on the default renderer.
- Verified on the build machine (Windows 10 Pro 19045). A clean Windows 11 VM
  run has not been recorded; see `docs/UI_VERIFICATION.md`.
