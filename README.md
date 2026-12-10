# ZeroDay Scanner

Windows-first C++20 / Qt 6 Quick/QML application, inspired by
[Zero Breach](https://github.com/interplains/zero-breach).

**Status: Windows development build with tested local scanning and file response.**
The Qt Quick app supports folder or whole-local-drive inventory, streaming SHA-256,
405 pinned published indicators, extension counts, hash recurrence, scoped ignore,
registry/browser/host checks, saved reports and JSON export. Passive Windows
IPv4/IPv6 socket tables run in a background worker with process correlation and
an observed communication-path view and optional offline geolocation map.
Registry target hashes/offline trust, retained DNS events, known driver paths and
optional pinned YARA-X research patterns are implemented. Windows file findings support explicit
quarantine, verified restore and permanent deletion through a recovery journal.
Findings can be marked safe by exact SHA-256 (reversible, never overriding a
published indicator match), and name-only rules no longer flag Microsoft-signed
Windows system files such as `Windows.Data.Pdf.dll` as needing review.

This is not complete upstream parity or a production-security certification.
Some browser decoding/registry heuristics, request telemetry, full upstream fixture
parity, independent hardening and multi-platform releases remain open.
See [PLAN.md](PLAN.md), [docs/UPSTREAM_PARITY.md](docs/UPSTREAM_PARITY.md),
[docs/RESPONSE_SECURITY.md](docs/RESPONSE_SECURITY.md) and
[docs/VERIFICATION.md](docs/VERIFICATION.md) for exact limits.

## Intended capabilities

- Existing browser/file/Windows host indicator checks and evidence-graded findings.
- File inventory and progress by extension, including executable/script/documents.
- SQLite observations and SHA-256 history; repeat hashes mean seen before.
- Explicit quarantine, verified restore, permanent delete, and scoped ignore.
- Passive connection/listener inventories, process correlation, communication graph,
  optional request metadata, and optional offline endpoint geolocation.
- Responsive GUI, scan history, coverage gaps, local reports, platform capabilities.
- Planned, not implemented: duplicate-file finder with Smart select, storage
  cleanup for temp, caches and AI chat history, an obfuscated/malicious package
  scanner, a `node_modules` cleaner, a scan center with saved profiles,
  schedules, tray/background mode and notifications, Windows repair tools
  (DISM, sfc, chkdsk) with live logs, old-log cleanup, a storage usage tab
  (largest files/folders, by type and size), uninstalled-app leftovers cleanup,
  administrator mode, a fast parallel scan engine with automatic resource
  tuning, a regrouped dashboard, a final UI polish pass,
  HTML reports with system details, a "Mark as safe" option for trusted files,
  and installer upgrade detection (PLAN.md §8–24, roadmap M7–M24).
- Implemented: Scan center with saved profiles and a check queue, and a Dashboard
  built from saved results (M8).
- Implemented: administrator mode with a limited-mode fallback, database backup
  before upgrades, and a per-machine installer that detects upgrades (M9).
- Implemented: parallel hashing sized to the machine, faster folder listing,
  hash reuse for unchanged files and a lag-free findings list (M10, partial).
- Implemented: notification bell, Windows pop-ups from a notification-area icon,
  and an explicit close choice between background mode and quitting (M11/M25).
- Implemented: self-contained HTML scan reports with system details, complete
  paths, coverage and actions, and an option to hide computer and user names (M12).
- Implemented: Storage usage page with largest files and folders, totals by type
  and size range, size on disk, hard links counted once, read-only (M13).
- Implemented: duplicate finder with default exclusions, hard-link handling,
  per-copy keep/remove marks and Smart select; removal is not wired yet (M14).
- Implemented: Storage & caches page with a validated rule catalog (caches, Recycle
  Bin size, AI history, old logs), running-app skip and per-tier selections;
  read-only, removal is not wired yet (M15).
- Implemented: `node_modules` finder (plus optional build/tool caches) with
  lockfile and package-manager checks, link-safe sizing and per-folder marks;
  read-only, removal is not wired yet (M16).
- Implemented: Leftovers page (read-only) that reads the Uninstall, vendor, Run
  and service registry keys and lists folders and keys of uninstalled apps with a
  confidence level and the reasons; system names and anything referenced are
  never offered; marks only, removal is not wired yet (M17).
- Implemented: Packages page (static, read-only) that checks npm, Python and
  editor-extension packages for install-time execution, decode-then-execute and
  other review signals, with an offline IOC list (bundled entries are synthetic
  test data); findings join the Findings page for per-file review (M18).
- Implemented: batch removal from Storage usage picks, Duplicates, caches, AI
  history, old logs, `node_modules` and Leftovers through one confirmation popup
  that lists every item (Recycle Bin by default, permanent delete only with a
  "cannot be undone" acknowledgement), per-item revalidation, link-safe folder
  removal, a crash-recoverable cleanup journal and registry backup/restore for
  leftover keys. Tested on synthetic fixtures only; Recycle Bin moves are not
  exercised by tests (M19).
- Implemented: Schedules page and in-app scheduler: daily, weekly (chosen days)
  or every-few-hours read-only scans with idle, AC-power and full-screen
  conditions and a missed-run rule, running only while the app is open (window
  or tray); an optional per-user "Start with Windows" entry (off by default,
  created only from Settings after confirmation, limited mode, minimized to the
  tray) that the uninstaller removes. No Task Scheduler task and nothing runs
  when the app is closed (M20).
- Implemented: Watched folders page (optional, off by default): new and changed
  files in folders you choose are checked read-only, a few seconds after they
  stop changing, with the same hash, rules and indicator checks as the Scan
  center. Not real-time protection: changes can be missed (app closed, paused,
  too many at once) and are shown as a coverage gap with a folder re-check.
  Never quarantines or deletes; notifications show counts, not paths (M21).
- Implemented: System health page (new System group, administrator mode): four
  read-only Windows checks from a fixed allow-list (DISM CheckHealth and
  ScanHealth, `sfc /verifyonly`, read-only `chkdsk` on one local drive) run from
  the System32 folder with live output, parsed progress, Stop, a log file per run
  and a history. Results are worded as the tool states them. No repairs yet (M22).
- Implemented: Repairs and guided repair on the System health page, kept apart
  from the checks: DISM RestoreHealth (Windows Update, disclosed, or a local
  WIM/ESD/mounted-image source with `/LimitAccess`), `sfc /scannow`, `chkdsk X: /f`
  and `/r` (scheduled for the next restart when the drive is in use, with the
  `chkntfs /x` cancel instruction; the app never restarts the PC). Each repair needs
  a confirmation naming the exact command; repairs cannot be stopped (chkdsk only
  before it starts checking). Real repairs are not yet tested on a VM (M23).
- Implemented: UI polish (M24): themed title bar with native caption behaviour on
  Windows (drag, double-click maximize, resize borders, Aero Snap, maximize-button
  snap-layouts hit test), header search box and fuzzy Ctrl+K command palette,
  Comfortable/Compact density, tighter spacing and type scale, backslash paths everywhere.
  Snap layouts, multi-monitor DPI moves and maximized insets are not yet checked by hand (M24).
- Implemented: professional interface system refresh: a documented evidence-first
  design direction, restrained ink/teal semantic tokens, stronger page hierarchy,
  consistent status icon fields and a clearer saved-evidence Dashboard. It does
  not add scan capabilities or change response safety boundaries.
- Implemented: selection and review UX follow-up (M25): checkboxes now identify
  items included in a batch while switches are reserved for on/off settings;
  saved scans can be filtered by outcome and sorted by date or finding count;
  closing asks whether to run in the notification area or quit.
- Implemented (M27, synthetic tests only): space scans leave out Windows and
  installed programs. Storage usage and Duplicates never enter the Windows folder,
  Program Files, ProgramData, drive-root system folders (Recycle Bin, System Volume
  Information, recovery and update staging), per-user Programs and WindowsApps, or
  the install folder of any app in the Windows uninstall list, and never count page,
  hibernation or swap files; skipped locations are reported as not scanned, not as
  clean. Storage usage adds Caches and temporary files and Logs types, sort and
  minimum-size filters for the largest files, and a read-only Empty folders list.
  Leftovers remember installed app names locally (names, publishers and dates; can
  be cleared) so apps uninstalled later are recognised with high confidence. The
  cache catalog (version 2, 60 rules) adds Windows internet, thumbnail, Delivery
  Optimization and per-user error-report entries, browser offline data and common
  app caches; most new rules are unverified on a real PC and say so. Layout fixes:
  collapsed-sidebar icons, badges stacking inside rows, and button labels sitting
  off-centre from their icons; the UI test now checks overlapping items. Quit
  now ends the whole process instead of leaving it running without a window.
- Implemented: a virtualized directory tree derived in C++ from the bounded live
  file preview, stored-scan identity filters on Findings, and a guarded one-time
  Windows image-backup workflow using an absolute System32 tool, a separately
  selected writable drive, administrator mode, exact-command confirmation and
  streamed output. The command policy is synthetically tested; no real image or
  recovery was run, so the UI states that restore is not tested.
- Implemented: Windows packaging refresh (M6, Windows part): package version read from
  CMake, SQLite-only Qt SQL driver, `docs/THIRD_PARTY.md` shipped as
  `THIRD-PARTY-NOTICES.md` with a Start menu link. The setup compiles with Inno Setup but has
  not been run; it is unsigned. Linux, Android and Apple packaging remain open.

## Build the portable core now (Windows)

Requirements: installed MSVC x64 tools, Windows SDK, Visual Studio CMake/Ninja.
The helper discovers Visual Studio and configures its environment for this process.
It installs nothing and builds with two jobs for the current 8 GB machine.

```powershell
./scripts/build.ps1 -Preset core-debug
```

This builds `build/core-debug/zeroday_core_tests.exe` and runs CTest. This executable
is a test runner, not the scanner GUI. Build outputs are ignored by Git.

## Build the GUI after Qt SDK setup

This machine has the pinned desktop kit installed at `C:\Qt\6.8.3\msvc2022_64`.
It includes Core, Gui, Qml, Quick, Quick Controls 2, Quick Dialogs 2, Sql, Network, the
SQLite plugin, QML linting, and deployment tools. Qt Creator is not required.

```powershell
./scripts/build.ps1 -Preset desktop-release -QtRoot 'C:\Qt\6.8.3\msvc2022_64'
```

The current generated executable is:

```text
build\desktop-release\zeroday_scanner.exe
```

The build helper now stages the Qt runtime beside the executable by running
`windeployqt --release --compiler-runtime --qmldir qml` from the imported Visual
Studio developer environment. This copies the `platforms\qwindows.dll` plugin plus
Qt 6.8 DirectX shader compiler files such as `dxcompiler.dll` and `dxil.dll`;
without those files, Windows may show “no Qt platform plugin could be initialized”
even when `qwindows.dll` is present. Qt builds also expose a
`zeroday_scanner_qmllint` target; it currently runs clean. Before distribution,
include the applicable runtime/dependency notices and repeat deployment from a
clean build.

At launch, the shell creates/migrates its own SQLite database under Qt's
`QStandardPaths::AppLocalDataLocation`. It displays the actual path and initialization
errors in Settings. No scan starts on launch. SQLite metadata is not encrypted.
Schema version 2 migrates version 1 databases and preserves their records.
Interrupted response journals are checked without automatically changing files.

## Portable core on Linux

With a C++20 compiler, CMake >= 3.24 and Ninja installed:

```sh
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug
```

Linux/Android GUI builds and OS collectors have not been verified. Android needs a
matching Qt Android kit, SDK/NDK and JDK; its supported scan scope will be narrower.

## Schema validation

Python 3 is a development-test dependency only, not an application runtime dependency.
The standard library's SQLite module validates the bundled migration in memory:

```text
python tests/test_schema.py
```

On this machine, the initial schema tests used Python already present in Kali WSL:

```powershell
wsl -d kali-linux --exec python3 /mnt/d/Mujtaba_data/zeroday_scanner/tests/test_schema.py
```

## Layout

```text
assets/brand/    original supplied artwork, FFmpeg crops, embedded-image SVGs, Windows icon
src/core/        portable evidence, action-policy, and statistics types
src/app/         Qt bootstrap, local SQLite initialization, read-only scan worker
src/storage/     versioned schema
src/platform/    bounded Windows/local collectors and optional pattern engine
src/response/    explicit Windows file response and journal recovery
qml/            responsive shell
tests/          synthetic core and schema checks
scripts/        repeatable build helper
docs/           architecture, parity matrix, verification, attribution
```

Read [AGENTS.md](AGENTS.md) before changing code. Third-party licensing and reference
provenance are recorded in [docs/ATTRIBUTION.md](docs/ATTRIBUTION.md). Pinned IOC
data and separately licensed research rules are included with their notices.

## Optional patterns and Windows package

Run `./scripts/install-pattern-engine.ps1` and rebuild to enable the pinned
YARA-X C API. No Rust compiler is required. The development kit uses about 81 MiB
plus its 19 MB archive; the runtime DLL adds about 21 MiB to the app. See
[docs/PATTERN_SCANNING.md](docs/PATTERN_SCANNING.md).

`./scripts/package.ps1 -QtRoot 'C:\Qt\6.8.3\msvc2022_64'` builds/tests and stages a
fresh portable development folder and ZIP under `dist/`, with Qt plugins,
dependency notices, SDK SBOMs and a SHA-256 manifest. This is an unsigned local
test bundle; signing, clean-machine acceptance and public licensing review remain
open. Keep the folder intact; the EXE depends on its accompanying files.

`zeroday_scanner.exe --smoke-test` renders with a disposable database and exits.
It does not scan files or profiles. Normal launch uses the persistent workspace.

## Branding and resizing

The logo now uses the user's original image, cropped with FFmpeg, rather than a
redrawn approximation. PNGs are used directly in QML, matching SVG files embed the
same original pixels, and a multi-size ICO is embedded in the Windows executable.
The SVGs preserve appearance but are not editable vector tracings. See
[assets/brand/README.md](assets/brand/README.md) for crops and reproduction steps.

The window supports sizes down to 360 × 360 logical pixels. Navigation switches
to a dropdown below 1050 pixels; cards stack according to the available content
width. Hero and data rows grow with wrapped content, and short windows scroll.
Desktop CTest includes rendered layout checks for all seven pages, both themes,
empty and synthetic populated models, long paths/IPv6 addresses, scrolling, and
keyboard navigation at eight sizes and at 100%/150% display scaling. Captures are
saved under `build/desktop-release/ui-captures-100pct` and `ui-captures-150pct`.

`zeroday_ui_tests.exe` is a developer test runner; the application to open is
`zeroday_scanner.exe`. The runner now configures the selected SDK's offscreen
plugin and QML paths before Qt startup, independently of CTest or shell settings.
Missing SDK/plugin dependencies produce a console diagnostic before GUI startup.
Run `build/desktop-release/zeroday_ui_tests.exe --check-startup` for a quick
headless plugin/QML/render check. It does not scan files or collect connections.

## Desktop interface redesign (2026-11-07)

The seven-page Qt Quick interface now uses a shared ink/teal theme, bundled IBM Plex Sans, Lucide vectors, responsive sidebar and command palette. Searchable/sortable file and finding views, cooperative inventory pause, reduced-motion/start-paused preferences, and confirmed verified vault-copy deletion are implemented. Existing collectors and evidence boundaries are preserved. See CHANGELOG-UI.md and docs/UI_VERIFICATION.md for the redesign scope and acceptance results.

## Windows installer

`./scripts/installer.ps1` builds, tests, deploys and compiles
`dist/ZeroDayScanner-Setup-<version>-x64.exe` (Inno Setup 6; version read from
`CMakeLists.txt`). The setup targets Windows 10 1809+ and Windows 11 x64, installs
per-machine under Program Files (administrator approval through UAC), detects
upgrades, bundles the Qt and MSVC runtimes, ships third-party notices, and creates
Start-menu and desktop shortcuts. Uninstall removes the Start with Windows entry and
keeps the workspace. It is unsigned and has not been run on a clean machine yet.
Details and limits: [docs/INSTALLER.md](docs/INSTALLER.md).
