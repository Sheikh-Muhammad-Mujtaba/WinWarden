# Windows installer

`scripts/installer.ps1` produces `dist/WinWarden-Setup-<version>-x64.exe`,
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
| Install scope | Per-machine in `Program Files\WinWarden`; setup asks for administrator rights through UAC. Required because the app itself runs as administrator after its own UAC prompt (PLAN.md §17); an elevated app must not live in a folder standard users can change. |
| OS check | Refuses Windows older than 10.0.17763 (Qt 6.8 minimum) and non-x64 systems. Windows 11 on ARM64 runs x64 emulation (`x64compatible`); not tested. |
| Runtime | Qt 6.8.3 runtime from `windeployqt`, plus app-local MSVC 14.x runtime DLLs from the Visual Studio redistributable folder. The Universal CRT is part of Windows 10/11. No `vc_redist` run. |
| Shortcuts | Start menu: app, compatibility graphics (`--software-renderer`), read-me, uninstall. Desktop shortcut is selected by default and can be cleared. |
| Upgrade | Fixed `AppId`. Setup detects an installed copy and says so on its first page. There is no folder page: the program always goes to `Program Files\WinWarden`. A copy in any other folder (for example `D:\WinWarden`, which standard users can usually change) is removed with its own uninstaller after confirmation, and its "Start with Windows" entry is pointed at the new copy; the workspace is kept. `scripts/test_installer_upgrade.ps1` checks the move, an in-place upgrade, a silent repair and uninstall with per-user test copies (CI runs it). A newer setup upgrades in place, the same version offers a repair, an older setup asks before downgrading. An earlier per-user copy is uninstalled first after confirmation (workspace kept). Folders from the previous `windeployqt` output and top-level DLLs are removed before copying so old and new Qt plugins never mix. Restart Manager asks to close a running instance. On first launch after an upgrade the app copies its database to `zeroday.sqlite3.v<old>-<time>.bak` before migrating and refuses to migrate if the copy fails. |
| Uninstall | Settings > Apps or the Start-menu entry. Program files are removed. The workspace `%LOCALAPPDATA%\WinWarden\WinWarden` (history, logs, quarantine vault) is kept and its location is shown, because deleting it would destroy quarantined copies without consent. |
| Start with Windows entry | An optional per-user value `WinWarden` (`ZeroDayScanner` before v0.3.0) under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, created only from Settings after confirmation. The uninstaller deletes it (for the account that runs the uninstaller). It starts the app with `--background --no-elevate`: minimized to the tray, limited mode. |
| Silent | Standard Inno switches, e.g. `/VERYSILENT /SUPPRESSMSGBOXES` (needs an elevated caller). Silent upgrades skip the repair question; a downgrade still asks. |
| Administrator mode | On launch the app asks for administrator rights through UAC (Settings can turn this off). Declining keeps it running in a labelled limited mode with a "Restart as administrator" button. `--no-elevate` skips the prompt for one launch. |

## Trade-offs and limits

- App-local MSVC DLLs are not serviced by Windows Update. Rebuild and redistribute
  the setup to pick up runtime fixes.
- The setup and the executable are **not code-signed**. SmartScreen will show
  "Windows protected your PC" on other machines until a code-signing certificate
  is used (`SignTool` in the Inno script). Do not describe the build as signed.
- `--software-renderer` uses Qt Quick's software scene graph for GPUs, remote
  sessions or VMs without working Direct3D 11. It is opt-in. The automated
  layout tests render offscreen with the software backend; the default
  Direct3D 11 path was startup- and visually checked on the build machine.
- Verified on the build machine (Windows 10 Pro 19045). A clean Windows 11 VM
  run has not been recorded; see `docs/UI_VERIFICATION.md`.

## Releases and CI

`.github/workflows/windows.yml` runs on every push and pull request: schema and
contrast tests, Qt 6.8.3 install, pinned/hash-verified YARA-X kit, full build,
CTest suite, deployment and installer compile. The setup, `.sha256` and
portable zip are kept as workflow artifacts for 30 days.

To publish a version:

1. Set `project(WinWarden VERSION x.y.z)` in `CMakeLists.txt` (the
   workflow refuses a tag that does not match), plus `AppVersion` in `main.cpp`
   and the `assets/brand/winwarden.rc` version fields.
2. `git tag -a vx.y.z -m "WinWarden x.y.z"` and `git push origin vx.y.z`.
3. CI publishes a GitHub pre-release with the artifacts. If a release for the
   tag already exists (for example one made from a locally verified build),
   CI leaves it untouched.
