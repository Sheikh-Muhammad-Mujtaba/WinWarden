# Desktop redesign acceptance

Environment: Windows x64, Qt 6.8.3 MSVC kit, Visual Studio 18, C++20.
All scan/response test artifacts are synthetic temporary files. UI fixtures never
scan the developer's files or profiles. Screenshots with rows are explicitly
synthetic layouts, not security findings from this computer.

## Checklist

- [x] Audit published before source changes; prior tested implementation saved in Git.
- [x] Dark/light palettes: 72 text pairs >= 4.5:1; lowest 4.94:1.
- [x] All QML color literals are centralized in Theme.qml.
- [x] Bundled IBM Plex Sans; monospace reserved for artifact text and hashes.
- [x] Original brand retained; distinct Lucide SVG icons share theme colors.
- [x] Minimum 840 x 640; compact/regular/wide and 1120-pixel sidebar boundary.
- [x] Fixed header, reachable page bottom, anchored sidebar status and trailing scrollbar.
- [x] Plain-text artifact rendering, long paths, long drive names and full hashes.
- [x] Keyboard sidebar activation, Ctrl+K search/Enter, typed file filtering and Escape.
- [x] Destructive dialogs name the exact artifact/hash and enforce confirmation gates.
- [x] New UI copy uses qsTr; reduced-motion preference removes animations.
- [x] 384 backend assertions and 13 SQLite schema tests passed.
- [x] Final packaged build and native Windows startup (see "Installer acceptance").

## Installer acceptance (2026-11-08)

Machine: Windows 10 Pro 22H2 (19045), 1920x1080. Release build, 6/6 CTest
suites passed (core, backend, QML layout at 100/125/150/200%) with no compiler
warnings, then `scripts/installer.ps1` produced
`dist/ZeroDayScanner-Setup-0.1.0-x64.exe` (~39 MB).

- [x] `/VERYSILENT /CURRENTUSER` install to a scratch folder: exit 0, no UAC prompt.
- [x] Desktop shortcut, Start-menu folder (app, compatibility graphics, read-me,
      uninstall) and HKCU uninstall entry created.
- [x] Installed copy started with PATH reduced to Windows system folders (no Qt,
      no Visual Studio): `--smoke-test` and `--smoke-test --software-renderer`
      exit 0 with empty stderr. Version resource reads 0.1.0.0 / 0.1.0-dev.
- [x] Visual check of the installed app: header, stat cards, drive picker and
      scan setup unclipped. Fixed a duplicated drive label ("C:/ · C:/ · Fixed")
      found in this check, then rebuilt.
- [x] Silent uninstall: exit 0; program files, shortcuts and uninstall key
      removed; `%LOCALAPPDATA%\ZeroDayScanner\ZeroDayScanner` kept by design.
- [ ] Clean Windows 11 VM / machine without Visual Studio: not yet run.
- [ ] Code signing: not done; SmartScreen warns on other PCs.

## Automated layout matrix

`tests/ui_layout_tests.cpp` loads the actual QML with inert controller fixtures.
It checks seven pages, two themes, empty/populated data, and eight window sizes:
840x640, 899x700, 900x700, 999x700, 1000x700, 1280x800, 1400x900 and 1600x1000.
CTest runs the matrix with scale factors 1.0, 1.25, 1.5 and 2.0: 896 scenarios.
The tests inspect horizontal containment, label height, scroll reachability,
sidebar/footer geometry, selected finding details and response dialogs. QML
warnings and errors fail the test. Native dialogs use Qt/Windows file pickers.

`tests/test_ui_contrast.py` calculates WCAG sRGB relative luminance directly from
the theme and writes [the pair-by-pair report](UI_CONTRAST.md).

## Before/after evidence

The per-screen change table and C++ API additions are in
[CHANGELOG-UI.md](../CHANGELOG-UI.md). [Before overview](ui/before-overview.png)
comes from the saved baseline. Final captures: [overview](ui/after-overview.png), [light theme](ui/after-overview-light.png),
[compact](ui/after-compact.png), [files](ui/after-files.png),
[findings/detail](ui/after-findings.png), [network](ui/after-network.png),
[quarantine](ui/after-quarantine.png), [history](ui/after-history.png),
[settings](ui/after-settings.png), [confirmation](ui/after-confirmation.png).
 the full generated matrix stays under
`build/desktop-release/redesign-*pct`.

## Practical limits

This is local development acceptance, not clean-VM certification or a public
signed release. Screen-reader metadata and keyboard paths are implemented;
Windows Narrator user testing and translated language catalogs are not completed.
Pause is cooperative at file-read boundaries. Full target totals and ETA are
unknown during discovery. The file table is a bounded live preview; complete
observations remain in SQLite. Network visibility is passive sockets and saved
collector evidence, not packet/request capture. Only reversible ignore decisions
have direct Undo; deletion cannot be undone.

The existing symbolic-link test is skipped when Windows lacks creation privilege;
real NTFS junction checks and the other response-boundary tests run.

## 2026-11-25 interface system refresh

The shared theme and high-reuse QML components were refined against the current
17-page application. The visual direction is recorded in `DESIGN.md`; it keeps
the bundled IBM Plex Sans and original brand assets, uses neutral evidence
surfaces, and limits teal to current selection, primary action and focus.

Validation for this refresh includes the desktop release build, QML compilation,
all four rendered layout scale suites, the WCAG contrast script and the SQLite
schema suite. The old images in `build/desktop-release/ui-captures-*` predate the
current application shell and are not treated as fresh acceptance evidence.
