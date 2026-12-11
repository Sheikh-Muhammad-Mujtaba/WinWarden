# Project verification

Date: 2026-11-07 (Asia/Karachi).

Verification results are recorded after execution below. An unexecuted check is
not a pass. Qt 6.8.3 MSVC x64 is now installed locally and the desktop target
has been built, linted, deployed, and startup-smoke tested.

## v0.2.0 release record — 2026-11-10

Run on `main` (M6 merge `b0edd81`) in the developer checkout, where the optional
YARA-X kit is present (pattern engine enabled), with
`./scripts/build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64`
(full build, deploy, no test filter):

- CTest: 16/16 passed (core policy, report, cleanup, maintenance, repair and other
  core suites; `backend_synthetic_fixtures`; `responsive_qml_layout`, `_highdpi`,
  `_125pct`, `_200pct`).
- `python tests/test_schema.py`: OK.
- `build\desktop-release\zeroday_scanner.exe --smoke-test`: exit 0.

The version was then bumped to 0.2.0 (CMake, resource file, installer default,
in-app labels) and the portable zip and installer were rebuilt for the release.
The release is unsigned and marked pre-release. Not verified: installing,
upgrading or uninstalling with the setup; running on a machine without Visual
Studio or Qt; Linux, Android and Apple builds; the real-system items listed in
PLAN.md "Roadmap completion record".

## Cache cleaning, Docker section and installer upgrade — 2026-12-11

- Cache cleaning: backend fixtures show a running app's cache is measured, selected by
  default and cleaned while a file held open without delete sharing stays and is
  reported "in use". Temp rule `min_age_days` is 0 (catalog version 4).
- Docker: 21 backend checks with a fake CLI (listing, tag merging, users, volume sizes
  from `system df --verbose`, quick selections, running container refused, order
  containers → images → volumes → build cache, no `--force` except `builder prune`,
  Docker's refusal reported as failed, stopped engine and missing install explained);
  core checks for size parsing and ID/name/reference validation. Not yet run against a
  live engine: Docker Desktop was not running on the development PC.
- Installer: `scripts/test_installer_upgrade.ps1` passed 16/16 locally (move from a
  custom folder with startup entry kept, in-place upgrade, silent repair, uninstall).

## Feature audit on the owner's PC — 2026-12-11

Read-only runs of each collector against this PC's real sources. A temporary,
uncommitted program printed counts and coverage states only.

- Indicators: 405 loaded (byte-identical to Zero Breach v0.1.8's feed).
- Network: 100 connections and listeners observed, all four parts completed, no
  indicator matches.
- Registry: 24 persistence entries checked, no matches; one part partial (5 COM target
  gaps within the documented limits).
- Browsers: 59,751 records checked; 9 matches of one published indicator, graded
  "contacted", needs review, across six Chrome profiles' cookie/HSTS metadata dated
  April to September 2026. Chrome Profile 1's History, Favicons and Cookies failed
  because Chrome was open; fixed in 0.3.5 by reading a temporary snapshot.
- Hosts: hosts file, DNS cache and driver paths checked, no matches. The DNS event log
  is partial because Windows DNS logging is off; the app never enables it.
- Automated suites at the time: all 16 CTest suites passing on CI for v0.3.4.

The removal journal showed permanent removals of a Qt SDK file (Duplicates) and of
Antigravity's settings folders (Leftovers) while both tools were installed. Both are
fixed in 0.3.5. `qmake.exe` was restored from its byte-identical `qmake6.exe`.

## v0.3.0 release build — 2026-12-10

Branch `feat/m25-ux-safety-workflows` after the version bump, `./scripts/installer.ps1`
on the development PC (Windows 10 Pro 19045):

- CTest 16/16 passed, including all four responsive layout suites.
- `zeroday_scanner.exe --smoke-test`: exit 0, no process left running; file version 0.3.0.0.
- Local setup `ZeroDayScanner-Setup-0.3.0-x64.exe`, SHA-256
  `7cd7c5d1cbb0ab658d8e90624150f77c2cd56426515c14e78707f1fe0c38e655`. The published
  release assets are built by the tag's CI run, so their hashes differ from this
  local build; use the `.sha256` files published with the release.
- The first PR CI run timed out `backend_synthetic_fixtures` at 60 s with no failed
  assertion; the limit is now 180 s.

Not verified: installing or upgrading with the setup on a clean machine; signing.

## M27 protected locations, cache types, layout and Quit fixes — 2026-12-10

Branch `feat/m25-ux-safety-workflows`, developer checkout, Windows 10 Pro 19045,
`./scripts/installer.ps1` (full configure, build, CTest, windeployqt, package, Inno Setup):

- CTest: 16/16 passed. `backend_synthetic_fixtures` (25,297+ assertions) covers the
  storage walk skipping a synthetic install folder, cache/log types, empty folders and
  installed-app history transitions (record, gone, empty read, reinstall, clear).
- Responsive QML layout at 100%, 150%, 125% and 200%: 544 scenarios each, 0 failures,
  now including a check that items placed by a layout do not overlap or spill out of
  their row after a rendered frame. That check first reported 10,193 failures (collapsed
  sidebar icons, badges stacking, list rows), all fixed. The run takes 141–182 s, so the
  CTest limit was raised from 180 s to 420 s.
- Core suites (core-debug, no Qt): 11/11 passed, including protected-location rules.
- `python tests/test_schema.py`: 28 tests passed (migration 012).
- `python tests/test_ui_contrast.py`: 72 pairs pass AA, minimum 4.94:1.
- `zeroday_scanner.exe --smoke-test`: exit 0 after 3.6 s, no process left running.
- Installer: `dist/ZeroDayScanner-Setup-0.2.0-x64.exe`, SHA-256
  `56678d208467c3b1fed589c0c6889a7d1a1d0f33b05f42fab9717e65d26f3fb9`. Unsigned; not
  installed or upgraded on a clean machine in this check.

Not verified: storage or duplicate scans of real drives with the real exclusion list;
the Quit watchdog under a stuck worker (it ends the process after 8 s by design, not
exercised by a test); cache rules marked unverified; installing the new setup.

## M25 accessible selection and review workflows — 2026-11-25

Branch `feat/m25-ux-safety-workflows`. The normal desktop output was locked by a
previous elevated background instance, so the same source was configured and
built cleanly in ignored `build/desktop-ux`; no installed or user file was used
as a test target.

- MSVC/Qt release build completed, including compiled QML for the close-choice
  dialog and shared checkbox.
- `backend_synthetic_fixtures` passed. Protected-location, running-owner and
  per-item revalidation coverage remains in that synthetic suite.
- Responsive QML layout passed at 100%, 125% and 150%. The 200% CTest wrapper
  reached its 180-second limit; running the same executable directly completed
  in about 152 seconds with `544 page/theme/size/data scenarios; keyboard,
  filters and confirmation gates; 0 failures`.
- `python tests/test_schema.py`: 27 tests passed.
- `python tests/test_ui_contrast.py`: 72 theme text pairs passed WCAG AA; minimum
  measured ratio 4.94:1.
- Deployed alternate executable `--smoke-test`: exit 0 using the Qt kit's
  offscreen platform plugin. It logged one 1451 ms startup heartbeat stall; no
  scan, repair, removal or backup was started.

Not verified by hand: close-dialog keyboard/screen-reader narration in a real
Windows desktop session, notification-area behavior on Windows 10 and 11, or
the visual balance of every populated cleanup row. Directory TreeView and
Windows image backup are planned M25/M26 work, not represented as completed UI.

Follow-up 2026-11-25: the stale elevated background instance that had locked the
standard output was terminated through the normal UAC flow. The normal
`build/desktop-release` target then linked and deployed successfully;
`backend_synthetic_fixtures` and `responsive_qml_layout` both passed, and the
deployed executable's `--smoke-test` exited 0. No scanner process remained after
the smoke test.

M25/M26 continuation 2026-11-25: added the bounded C++ directory hierarchy,
stored scan-identity filters and the guarded Windows image-backup controller/UI.
The release build completed; `responsive_qml_layout` passed, then
`backend_synthetic_fixtures` passed with 25,280 assertions after its new backup
policy checks caught and verified a `C` versus `C:` normalization correction.
The deployed executable's `--smoke-test` exited 0. No `wbadmin` process was
started and no backup destination was written. Real image creation, WinRE
recovery, interruption and insufficient-space behavior remain unverified and are
disclosed in the UI rather than claimed as accepted.

## M6 Windows packaging refresh — 2026-11-10

Branch `feat/m6-windows-packaging`. Scripts, installer script and docs only; no C++ or QML change.
`build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64` (no filter, with deploy): CTest 16/16
passed (backend 25,260 assertions, 0 failures). `python tests/test_schema.py`: 27 tests OK.
`build\desktop-release\zeroday_scanner.exe --smoke-test` exited 0.

`package.ps1 -SkipBuild` produced the portable folder and zip (about 140 MB staged; version 0.1.0 read from
CMakeLists.txt; `sqldrivers` holds only `qsqlite.dll`; `THIRD-PARTY-NOTICES.md`, `notices\`, `third_party\`
and the Qt SBOMs present; `yara_x_capi.dll` absent because the kit is not in this worktree). From that
folder, with PATH reduced to `C:\Windows\System32;C:\Windows` (no Qt bin), `zeroday_scanner.exe --smoke-test`
exited 0, so no DLL or plugin was missing for startup and offscreen QML rendering. `installer.ps1 -StageDir`
compiled `ZeroDayScanner-Setup-0.1.0-x64.exe` with Inno Setup 6 (successful compile, 34 s).

Not verified: running the setup (per-machine install, upgrade, repair, downgrade, per-user move,
uninstall incl. Run-value removal) which needs administrator rights and a disposable VM; the deployed
build on a machine without Visual Studio or Qt; code signing (none, the setup and exe are unsigned);
inclusion of the full LGPL/GPL texts and the Qt source offer in the package; Linux, Android and Apple
packaging (not built). `dist\` output is not committed.

## M24 UI polish — 2026-11-10

Branch `feat/m24-ui-polish`. Presentation and window chrome only; no feature behaviour, file action or
C++ policy changed. No compiler warnings (MSVC /W4 /permissive-). Full run `build.ps1 -Preset desktop-release
-QtRoot C:/Qt/6.8.3/msvc2022_64` (no filter, with deploy): CTest 16/16 passed, including
backend_synthetic_fixtures (25,260 assertions, 0 failures; about 45 s; one new check for the density
preference and its reset) and the four responsive QML runs (layout, high DPI 150 %, 125 %, 200 %; about
137-155 s each; 544 page/theme/size/data scenarios per run, 0 failures). `python tests/test_ui_contrast.py`:
70 text pairs pass AA, minimum 4.95:1 (Theme colours unchanged). `python tests/test_schema.py` OK (no
schema change). `zeroday_scanner.exe --smoke-test` after the deploying build exited 0.

New UI tests (in the layout runs, so at 100/125/150/200 %): the three title bar buttons exist, are visible,
have the labels and accessible names Minimize / Maximize / Close, take Tab focus, receive keyboard focus and
are at least 24 px; Space on the maximize button maximizes, the button then reads Restore, and Space
restores; the header search box exists and takes Tab focus, a pointer press reaches it, its clicked signal
opens the command palette, Space on it opens the palette, Escape closes it; the palette lists more than
10 entries before typing, "sysh" ranks System health first, "stor" ranks a Storage page first, nonsense text
shows nothing, "dens" finds the density setting, Enter runs and closes; Ctrl+K opens the palette while the
file filter text field has focus. The existing page-clipping check was relaxed from 64 to 40 px for the
shorter title bar. The inspection pass (text overflow and clipping) now also covers the title bar.

Smoke-test investigation: the deployed `build\desktop-release\platforms\` folder contains only
`qwindows.dll`. With `QT_QPA_PLATFORM=offscreen` Qt cannot load a platform plugin and aborts (fail-fast,
0xC0000409) before any application code runs. Setting `QT_QPA_PLATFORM_PLUGIN_PATH` to the kit's
`plugins\platforms` (which has `qoffscreen.dll`) makes the same exe exit 0. Not an app defect (the smoke test
creates no tray icon); no code change. The UI test runners load the offscreen plugin from the kit explicitly.

Real-window checks done by hand on this Windows 10 machine (125 % display scale, one monitor, normal
launch with `--no-elevate`): the themed title bar renders and the window opens without the system caption;
WM_NCHITTEST (sent to the window) returned caption for the free title bar area and the logo, client for the
search box, bell and sidebar, the maximize-button code over the maximize button, and the resize codes on the
left edge, top edge and top-left corner; clicking Maximize filled the work area above the taskbar and the icon
changed to Restore; clicking Restore returned to the previous size; double-clicking the free title bar area
maximized; clicking Close exited the process. A first build crashed on the maximize click (the event
filter wrote through a null result pointer for posted non-client messages); fixed and re-checked.

Not verified (needs a human): the Windows 11 snap layouts flyout on hovering the maximize button; Aero Snap by
dragging the caption to a screen edge or corner and Win+Arrow snapping; dragging the caption (the synthetic
drag used here did not move any window, so title bar dragging itself was only confirmed through the hit-test
result); resizing by dragging the borders and corners; the system menu on right-click of the caption;
moving the window between monitors with different scaling; maximized insets on real displays, multiple
monitors and with an auto-hide taskbar on each edge; the 1 px DWM frame, shadow and (Windows 11) rounded
corners on both Windows 10 and 11; the maximized and restored look with the taskbar on the top or sides;
screen reader announcements of the title bar buttons; high-contrast mode; an elevated (administrator) run;
before/after screenshots at all eight sizes and three scales; the Compact density look on every page; and
the findings-list lag (not changed in this milestone).

## M23 System repairs and guided wizard — 2026-11-10

Branch `feat/m23-repairs`. No compiler warnings in the changed files (the touched sources
were recompiled in the full run). Full run `build.ps1 -Preset desktop-release -QtRoot
C:/Qt/6.8.3/msvc2022_64` (no filter, with deploy): CTest 16/16 passed, including the new
core_repair_policy (346 checks, 0 failures), core_maintenance_policy (222 checks, 0
failures, unchanged), backend_synthetic_fixtures (25,259 assertions, 0 failures; about
43 s) and the four responsive QML runs (layout, high DPI, 125 %, 200 %; about 135-152 s
each). `python tests/test_schema.py`: 27 tests OK (new: repair result kinds accepted,
"fixed"/"healthy"/"repaired" refused, a version 10 table keeps its rows and index when 011
rebuilds it). Backend "Version 1 upgrades to 11" passes. `zeroday_scanner.exe --smoke-test`
after the deploying build exited 0.

Core (`tests/core_repair_tests.cpp`): checks and repairs are separate lists and resolvers
(neither resolves the other's ids); exact vectors for RestoreHealth (none, WIM, ESD,
folder source, always with `/LimitAccess`), `sfc /scannow`, `chkdsk X: /f` and `/r`;
rejected repair ids (near misses, case, whitespace, `&`, `|`, `;`, paths, `cmd`, `chkntfs`,
`bcdedit`, `shutdown`, embedded NUL); rejected drives for both chkdsk repairs; no drive for
DISM/sfc; a source only for RestoreHealth; 36 rejected sources (relative, UNC, `\\?\`,
forward slashes, spaces, quotes, `.`/`..`, `:` suffixes, shell characters, empty
components, wrong extension, non-ASCII, over 200 characters, index 0/-1/1000, folder with
index); tampered repairs (extra switches, other drive, check/repair flag swap, changed or
dropped `/Source`/`/LimitAccess`, other executable or id) are not plain; disclosures
(command, change, time, Windows Update, restart with `chkntfs /x X:`, stopping, power,
chkdsk answers); confirmation must match the exact command text and carry the Windows Update
or restart acknowledgement; fixed chkdsk answers (`Y` on the Windows drive, `N` then `Y`
elsewhere, none for other tools); stop policy per tool and the percentage rule; results on
recorded sample text (DISM repaired / completed / 0x800F081F / cannot repair, sfc repaired /
could not fix / clean / pending reboot, chkdsk scheduled / in use / codes 0-3); wizard state
machine (clean path skips RestoreHealth, corruption path offers it, failed steps stay
current, abort, explicit skips never counted clean, unknown DISM result leaves the choice to
the user, restart suggested only after a repair ran, nothing starts without `begin`).

Backend (a new block at the end of `tests/backend_tests.cpp`, test-only helper program; no
real DISM, sfc or chkdsk repair was run): limited mode, `run()` with repair ids, missing or
mismatched confirmation, missing acknowledgements, 12 malformed requests and a source the
platform cannot find are refused with nothing launched or recorded; RestoreHealth with
Windows Update and with a local WIM (`/Source:WIM:D:\sources\install.wim:3 /LimitAccess`
in the launched vector) recorded as `repairs_reported`; the repair log names the command
and acknowledgements; `sfc /scannow` has no Stop, refuses a stop request and runs to the
end; chkdsk on the Windows drive receives `Y` and is reported as scheduled; on another drive
`N` then `Y`; chkdsk can be stopped while waiting but not after its first percentage; the
wizard runs only on calls, refuses a repair that is not the current step, moves on after
results and skips, and ends with a summary and restart suggestion; production resolution
uses the absolute System32 path and refuses tampered repairs; the runner never kills a
non-stoppable run; destroying the controller during a repair returns at once, leaves the
tool running, logs it and the row is marked interrupted at the next start.

UI (`tests/ui_layout_tests.cpp`): the Repairs section is separate from the checks, lists four
repairs, disabled in limited mode; a prepared wizard (RestoreHealth with no result) shows six
steps and a disabled "Repair…" and "Skip step" for the current step only; no overflow at
840-1600 px, 100-200 % scale, light and dark.

Not verified: any real `DISM /RestoreHealth`, `sfc /scannow`, `chkdsk /f` or `/r` run — the
owner must run these on a disposable VM (Windows Update contact, a real install image
source, chkdsk's real prompts on English and other display languages, scheduling at restart
and cancelling with `chkntfs /x`, the window/tray close refusal during a repair); the
confirmation dialog and page by hand; an elevated run.

## M22 System health checks (read-only) — 2026-11-10

Branch `feat/m22-health-checks`. No compiler warnings in the new files. Quick run
`build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64 -SkipDeploy
-TestFilter 'core|cleanup|report|backend|responsive_qml_layout$'`: CTest 12/12 passed,
including core_maintenance_policy (222 checks, 0 failures), backend_synthetic_fixtures
(0 failures; about 38 s) and responsive_qml_layout (one run, 840-1600 px, light and
dark, including the System health page with 61 prepared output lines, a result and two
history rows). The three extra scale runs were not run. `python tests/test_schema.py`:
26 tests OK (one new: `maintenance_runs` accepts only one-letter drives, plain command
ids, known states and outcome kinds, bounded text, unique ids). Backend "Version 1
upgrades to 10" passes. A deploying build then `zeroday_scanner.exe --smoke-test` exited 0
(a non-deploying build run with offscreen exits 1 because Qt is not deployed there).

Core (`tests/core_maintenance_tests.cpp`): exactly four commands, none that changes the
system or contacts Windows Update; fixed argument vectors; the drive letter is upper-cased;
rejected ids (empty, case changes, spaces, newline, `&`, `|`, `;`, paths, `cmd.exe`,
`dism_restore_health`, `sfc_scannow`, `chkdsk_fix`); rejected drives (empty, two letters,
`C:`, `C:\`, `C /f`, `/r`, `/x`, `/scan`, UNC and `\\?\` forms, digits, shell characters,
non-ASCII look-alikes); a drive refused for commands that take none; tampered resolved
commands (extra arguments, `/f`, `/r`, `/RestoreHealth`, `/Source`, `/scannow`, another
executable or path) are not "plain"; exit-code and message reading on recorded sample
text (DISM clean/repairable/740, sfc clean/violations/could not run/repair pending,
chkdsk codes 0-3 and undocumented codes, cancelled, not started); progress parsing for the
DISM bar, sfc and chkdsk lines; the decoder on UTF-8, UTF-8 BOM, UTF-16LE with and without
BOM split at every byte position and fed one byte at a time, surrogate pairs, a lone
surrogate, bare CR redraws, OEM fallback, control characters, long lines, binary junk.

Backend (a block at the end of `tests/backend_tests.cpp` with the test-only
`zeroday_maintenance_helper` standing in for the tools; the real DISM, sfc and chkdsk
were never run): limited mode and 13 malformed requests refused with nothing launched or
recorded; an already running dism.exe reported; UTF-8, UTF-16 with and without BOM and OEM
output decoded; blank lines dropped; progress parsed and kept out of the view but its
milestones kept in the log file; exit 0 and non-zero codes read as documented; the log
file holds the command, program, output and exit code and lives in the log folder;
`revealLog` refuses files outside it; a 5,000 line flood leaves 2,000 lines in the view
with the dropped count while the file keeps all; Stop ends a hanging process, gives no
result and no notification, keeps the partial log and records `cancelled`; a second run is
refused while one runs; a missing program is reported as not started; history newest first;
an open run becomes `interrupted` when the database is reopened; the schema refuses bad
rows; the production resolver yields the absolute System32 path and fixed arguments for all
four commands (nothing started) and refuses tampered commands; the runner refuses relative
paths and arguments containing spaces or shell text.

UI (`tests/ui_layout_tests.cpp`): the System health page is in the navigation, shows the
output list, the result, history, the limited-mode explanation and Repairs as text, the Run
buttons are disabled without administrator mode, and no layout failure at 840-1600 px.

Not verified: the real DISM, sfc and chkdsk on this machine (output samples are
reconstructed from documented messages, not captured), an elevated run of the page, a
multi-hour chkdsk or ScanHealth, behaviour when the app is closed during a check (the job
object ends the tool; the run is marked interrupted at the next start), non-English Windows
message text (the result then reads as "no clear result" with the exit code), BitLocker
locked or removable volumes, the page by hand, and the three extra scale runs.

## M21 Watched folders — 2026-11-10

Branch `feat/m21-watched-folders`. No compiler warnings in the new files. Quick run
`build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64 -SkipDeploy
-TestFilter 'core|cleanup|report|backend|responsive_qml_layout$'`: CTest 11/11
passed — core_policy_and_counts, html_report_rendering, core_cleanup_catalog,
core_dependency_folders, core_leftovers, core_package_rules, core_removal_policy,
core_schedule_policy, core_watch_policy (56 checks, 0 failures),
backend_synthetic_fixtures (25,035 assertions, 0 failures; about 36 s), and
responsive_qml_layout (one run, 840–1600 px, light and dark, including the Watched
folders page with four prepared rows: long path, gap, error, paused/checking). The
three extra scale runs were not run. `python tests/test_schema.py`: 25 tests OK (one
new: watched folders start off, unique paths, bounded values). Backend "Version 1
upgrades to 9" passes. A deploying build then `zeroday_scanner.exe --smoke-test`
exited 0 in a normal desktop session; with `QT_QPA_PLATFORM=offscreen` the deployed
exe exited -1073740791, which was not investigated (the UI test runner, which uses
offscreen, passes).

Core (`tests/core_watch_tests.cpp`): transient and partial-download names ignored and
final names not; folder validation (empty, drive roots, same folder with other case
and slashes, child, parent, lookalike sibling, app data folder and its parent/child);
debounce (not released early, repeated changes merge and restart the wait, original
spelling kept, released once); ignored names never queued; bounded queue (new paths
refused when full, overflow flag and counter, a flood of 1,000 paths leaves the size
unchanged, known paths still merge); batch size and oldest-first order; bounded retry of
unreadable files and `done()`; clamping of degenerate configuration.

Backend (a block at the end of `tests/backend_tests.cpp`, real `ReadDirectoryChangesW`
on a synthetic folder under the temporary directory, waits capped at 15–30 s): invalid
folders refused and not stored (empty, missing, a file, the app data folder, a drive
root, duplicate, child); new folders stored switched off; a file written while off is
neither queued nor checked; switching on persists and starts watching; a new file, a
nested file and a double-extension name are checked after they settle and the last one
yields a finding through the normal pipeline; a `.crdownload` file is not checked and
its renamed final name is; checks are saved as scans; file names, sizes, modified times
and SHA-256 of every fixture file are unchanged and nothing was moved or deleted; the
notification holds counts and no path and is sent once; an overflow through the test
hook marks a gap, raises one notice and offers a rescan, and the rescan checks the file
missed while off and clears the gap; a queue capacity of 3 with 10 new files marks a gap
and stays bounded; Pause all stops watching, files written meanwhile are not checked and
resuming flags a gap; a busy probe (a manual scan) delays checks until it clears;
folders reload after a restart and do not watch until started; removing a folder leaves
its files; no storage means no watched folders.

Not verified: the real 64 KiB `ReadDirectoryChangesW` buffer overflowing (the overflow
path is exercised through a hook and the queue bound with a small capacity), a watched
folder on a removable or network drive that disappears, real browser downloads, cloud-
sync clients, antivirus products touching the folder, locked files beyond the retry
policy, the Watched folders page by hand (it is only layout-tested with prepared rows),
Pause all and a coverage gap through the real UI, and any long-running soak. No
benchmark was run; the live check uses one reader and a background plan by design.

## M20 Schedules — 2026-11-10

Branch `feat/m20-schedules`. No compiler warnings in the new files. Quick run
`build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64 -SkipDeploy
-TestFilter 'core|cleanup|report|backend|responsive_qml_layout$|schedule'`: CTest
10/10 passed — core_policy_and_counts, html_report_rendering, core_cleanup_catalog,
core_dependency_folders, core_leftovers, core_package_rules, core_removal_policy,
core_schedule_policy (91 checks, 0 failures), backend_synthetic_fixtures (24,969
assertions, 0 failures), responsive_qml_layout (one run, 840–1600 px, light and dark,
including the Schedules page with prepared rows and its editor open). The three
extra scale runs (`_highdpi`, `_125pct`, `_200pct`) were not run for this
milestone. A second, deploying build (`build.ps1 ... -TestFilter core_schedule`)
ran `windeployqt`, and `zeroday_scanner.exe --smoke-test` and
`--smoke-test --background` both exited 0. `python tests/test_schema.py`: 24 tests
OK (one new: schedule cadences, ranges, weekday and interval bounds, missed-run
values, name and result length). Backend "Version 1 upgrades to 8" passes.

Core (`tests/core_schedule_tests.cpp`, fake US Eastern zone for 2026 and fixed
offsets): calendar arithmetic and leap days; daily, weekly day lists (Tuesday to
Thursday, Thursday slot to Monday, weekend list, a single weekday), weekday taken
from the local calendar and not UTC, intervals and their bounds; disabled and
invalid schedules never produce a next run; DST — the nonexistent 02:30 runs once
after the gap at 03:30, the repeated 01:30 runs once at its first occurrence, a
handled slot is not repeated; conditions (unreadable idle, power and full-screen
states count as not met); decisions (wait, run, defer with a reason, skip after
the 2-hour window, run-when-possible after it, conditions still honoured for a
catch-up, no backlog after several missed days); descriptions; unknown or mutating
check names cannot be scheduled.

Backend (fake clock, fake job runner, fake startup backend; temporary database):
invalid schedules refused (unknown, non-read-only or target-less profile, missing
target folder, weekly with no day, unknown cadence, blank name); a due schedule
starts its profile exactly once and is not started again while running; the
finished result and last run persist and reload; a run left "Running" when the app
closed reloads as interrupted; AC condition defers and then starts; a busy runner
delays the run; disabled schedules do not run and re-enabling does not replay;
skip and run-when-possible missed rules, one notice for a skipped run with no
path in it; a failed start is reported once and not retried every tick; the
scheduler only ever starts the named profile with its saved target; weekday list
respected; removal persists; no storage means no schedules. Start with Windows:
off by default, nothing written without confirmation, the stored command is quoted
and ends in `--background --no-elevate` with no elevation switch, an entry for
another copy is flagged, removal, a refused write, a relative path or a path with
a quote gets no entry, no backend means unavailable. These tests never touch the
real registry or Task Scheduler.

Not verified: a real sign-in start through the HKCU Run key (the real
`QSettings` registry backend is untested by design); the real Windows idle time,
power source and full-screen/presentation readings (`SHQueryUserNotificationState`,
`GetSystemPowerStatus`, `GetLastInputInfo`) — only the policy is tested with
injected states; DST on a machine whose time zone observes it (only a fake zone
and fixed offsets are tested; the Qt zone adapter is untested); sleep/resume and
clock changes with the real timer; the Schedules page and the Settings
confirmation dialog by hand; the Inno Setup script change (uninstall removes the
Run value) was edited but not compiled or run; Task Scheduler, monthly or
once-only schedules, a maximum run time, "Pause all jobs" in the tray and the
Dashboard next-run line are not built.

## M19 Batch removal — 2026-11-10

Branch `feat/m19-batch-removal`. No compiler warnings in the new files. Full run
`build.ps1 -Preset desktop-release -QtRoot C:/Qt/6.8.3/msvc2022_64` (no filter):
CTest 11/12 passed — core_policy_and_counts, html_report_rendering,
core_cleanup_catalog, core_dependency_folders, core_leftovers, core_package_rules,
core_removal_policy (78 checks), backend_synthetic_fixtures (24,892 assertions,
0 failures), responsive_qml_layout, _highdpi, _125pct (448 scenarios each, 0
failures); `responsive_qml_200pct` reported 1 horizontal overflow on the Storage
usage page at 1280x800 (the intermittent M13 overflow already recorded below) and
passed when rerun alone through CTest (448 scenarios, 0 failures, 126.9 s). The
first full attempt showed the 200% run taking 126 s against the 120 s CTest limit
(0 failures when run directly), so the UI test timeout was raised to 180 s.
Because CTest failed, `build.ps1` skipped deployment; `windeployqt` was then run
by hand and `zeroday_scanner.exe --smoke-test` exited 0.
`python tests/test_schema.py`: 23 tests OK (two new: journal sources/modes/states,
and no registry action without a verified backup).

Core (`tests/core_removal_tests.cpp`): source allow-list, popup gate (empty,
acknowledgement, nothing runnable), plans (no Recycle Bin = skipped, never a silent
permanent delete; registry always backed up), path normalization and containment
(dot-dot, sibling prefixes, drive roots, UNC/streams/ambiguous names), regenerable
folder names, registry key parsing and eligibility (protected names, nested keys,
own key, test root only with the test parent), journal recovery states.

Backend (synthetic files under the temporary folder; registry only under
`HKCU\Software\ZeroDayScannerTests\fixture-<uuid>`, deleted afterwards): permanent
delete and its journal row; skips for changed size, same size/time with changed
content (hash), changed time, a hard-linked file, a file held open for writing
("in use"), an item outside its root, dot-dot paths, the app database, a Windows
location and a wrong source/target pair; Recycle Bin mode on a drive without one
is skipped and journaled; duplicates refused when the kept copy differs by one
byte or is missing, removed when identical; `node_modules` with a read-only file
and a junction to an outside folder removed with the junction removed as a link
and its target intact; a non-regenerable folder and a `node_modules` that is
itself a junction refused; a cache rule removing only old matching files
(settings, newer files, folders and a junction kept) and skipped while its owner
"runs"; injected crashes after `started` and after removal leave `started`/
`pending` rows that recovery turns into `interrupted`/`skipped` without repeating
anything; registry backup, verified delete, restore (values compared), single
restore, restore refused over an existing key, delete refused after the key
changed; leftover recheck; controller gating (acknowledgement, mode switch clears
it, no-Recycle-Bin items) and one confirmed end-to-end batch.

UI: the popup with 12 prepared items (one flagged without a Recycle Bin) opens,
fits 840x640, gates confirm on the acknowledgement and closes with Escape without
removing anything (screenshot `dialog-batch-removal.png`).

Not verified: real Recycle Bin moves (tests never add items to the developer's
Recycle Bin), removable drives, locked files held by real apps, administrator-mode
removal under Program Files, ProgramData or Windows logs, HKLM keys, very large
trees, and the pages by hand. No benchmarks were run for removal.

## M18 Package scanner — 2026-11-10

Branch `feat/m18-package-scanner`. Desktop build with no compiler warnings in the
new files. One quick run
(`build.ps1 -Preset desktop-release -SkipDeploy -TestFilter 'core|cleanup|report|backend|responsive_qml_layout$'`):
CTest 8/8 passed (core_policy_and_counts, html_report_rendering,
core_cleanup_catalog, core_dependency_folders, core_leftovers,
core_package_rules, backend_synthetic_fixtures, responsive_qml_layout).
`zeroday_package_tests` 87 assertions, 0 failures; `zeroday_backend_tests` 24,785
assertions (including the package block and its benchmark fixtures), 0 failures;
`zeroday_ui_tests` 448 scenarios, 0 failures, with the Packages page in the
navigation check and its 4 prepared rows listed. One non-SkipDeploy build, then
`zeroday_scanner.exe --smoke-test` exited 0. No schema change, so
`tests/test_schema.py` was not run.

Core (`tests/core_package_tests.cpp`, inert strings only): package.json parsing
(BOM, escapes, truncated input), install-command rules and token boundaries,
install-target extraction, decode-then-execute (JS, Python, PowerShell; far
decoders not paired; `cursor.execute` not `exec(`), bounded in-memory decoding of
a harmless marker (base64, hex, two layers, binary described, output bounded),
obfuscation (`_0x` names, long literals, embedded images and source maps and
low-entropy runs excluded), a benign minified bundle with no signals, credential
path plus egress, native drop, `.pth`, typosquat names, edit distance, IOC list
parsing and exact name/version matching, and classification (only an IOC match is
high; heuristics never exceed medium).

Backend: a synthetic tree with a project, installer/decoder/credential/pnpm/
nested/scoped packages, an exact and a different-version IOC package, a typosquat
name, an obfuscated package, a 2 MiB oversized file, a Python `.pth`, an IOC
`dist-info`, a clean package and two editor extensions. Checks: counts, rule and
severity per package, project manifests read for install targets only, IOC
matches exactly three, weak-only packages listed without a file finding, the
oversized file reported as a gap and not read, 10 findings saved (3
`known_malicious`, 7 `needs_review`, `file-pattern`/`on-disk` grades), the stored
hash equals the SHA-256 of the file, a `partial` scan and coverage row, a
counts-only notification, filters, cancellation, ecosystem switches, files
unchanged, and that a package finding is an eligible per-file quarantine request
(selection only; nothing is quarantined). Benchmark: 60 packages, 1,860 files,
7,214 KiB read in 314 ms (one run, warm disk).

Not verified: a scan of this PC's real packages (no real false-positive rate, no
benchmark on real `node_modules`), real IOC data (the bundled list is synthetic),
the page by hand, a quarantine executed from a package finding, administrator
mode. Not built: YARA-X rule pack, archive and wheel inspection, whole-package
removal (M19).

## M17 Uninstalled-app leftovers — 2026-11-10

Branch `feat/m17-leftovers` (merged with main after M16). Desktop build with no
compiler warnings in the new files. One quick run
(`build.ps1 -Preset desktop-release -SkipDeploy -TestFilter 'core|cleanup|report|backend|leftover|responsive_qml_layout$'`):
CTest 7/7 passed (core_policy_and_counts, html_report_rendering,
core_cleanup_catalog, core_dependency_folders, core_leftovers,
backend_synthetic_fixtures, responsive_qml_layout). `zeroday_leftover_tests` 41
assertions, 0 failures; `zeroday_backend_tests` 22,836 assertions (new
leftovers), 0 failures; `zeroday_ui_tests` 416 scenarios, 0 failures, with the
Leftovers page in the navigation check and its 5 prepared rows listed.

Core (`tests/core_leftover_tests.cpp`): name normalisation and matching
(filler words, whole-word prefix, short names never match), the protected list,
command-line target parsing, path containment per folder, orphan detection
(system components excluded), exclusion of installed apps, publisher matches,
install folders, service-referenced folders and system names, a running
program's folder as protected, High/Medium/Low confidence, missing-target
entries. Backend: injected inventory, vendor keys, Run entries, service and
process lists and synthetic ProgramData/AppData folders under a temporary
directory; the real registry is never read in tests. Checks: sizes and file
counts, reasons shown, nothing pre-selected, protected rows refuse marking,
"Mark all High" skips Medium and Low, filters, a counts-only notification,
fixtures unchanged, cancellation reported.

Not verified: a scan of this PC's real registry and folders (so no benchmark and
no check against real false positives), administrator mode, the page by hand,
`--smoke-test` (no deploy build was made), `python tests/test_schema.py` (no
schema change). Not built: scheduled tasks, Store/AppX and MSI product
inventories, shortcuts, shell extensions, file associations, earlier-install
history.

## M16 node_modules and dependency-folder finder — 2026-11-10

Branch `feat/m16-dependency-folders`. Desktop build with no compiler warnings.
Targeted runs after the last code change: `zeroday_dependency_tests` 60 checks,
0 failures; `zeroday_backend_tests` 22,808 assertions, 0 failures;
`zeroday_ui_tests` at 100% scale, 384 scenarios (12 pages), 0 failures.
core-debug CTest 4/4; schema 21/21. One full `build.ps1 -Preset desktop-release`
run: CTest 8/9 passed; `responsive_qml_200pct` reported 3 horizontal-overflow
failures on the Storage usage page (M13, not changed here) at 900, 1400 and
1600 px; `zeroday_ui_tests` rerun alone at 200% passed with 0 failures, so this
looks intermittent and is not fixed here. After `windeployqt`, `--smoke-test`
exit 0.

Core (`tests/core_dependency_tests.cpp`): folder detection (case, extras off by
default, look-alike names), discovery skips (drive-root system folders,
version control), lockfile names and case, folders named like lockfiles,
package-manager guess from lockfiles and from `node_modules` markers (lockfile
wins), installed-app locations (Program Files, AppData, editor extensions,
drive-root Windows vs a nested `Windows` folder), warnings and selectability
(no lockfile, no manifest needing an explicit tick, several lockfiles, pnpm
store, installed app, partly measured, Python caches, `.next` with and without
`package.json`), last activity and ages.

Backend (synthetic tree in the test's working folder): five top-level
`node_modules` found; the nested `node_modules` and one inside `.git` are not
reported; proj-a measured with its nested folder (1,310 bytes, 3 files); an
in-folder hard link counted once and a hard link shared with another folder
flagged in both and counted once in the total; a real NTFS directory junction
inside `node_modules` (pnpm-like) not followed and its target not counted;
missing lockfile and pnpm layout warned; Yarn and Bun recognized; a folder
without `package.json` needs an explicit tick and is skipped by "Mark all
shown"; an unreadable folder (empty DACL) makes its row partly measured, is
listed as a problem and makes the run incomplete; extras add `.next` and
`__pycache__`; choosing a `node_modules` folder itself measures it with its
project; nothing is pre-selected; filters (path, size, age, kind, drive) and
sorts work; the notice has no paths; a folder under AppData (the temp folder)
is not selectable; a cancelled run is marked cancelled; no fixture file
changed. The file symbolic-link fixture was skipped (no symbolic-link
privilege on this PC); the junction covers links.

UI: the page is rendered with a prepared result (five rows: partly measured,
pnpm without lockfile, no manifest, installed app, `__pycache__`) at all eight
sizes and both themes.

Benchmark: 40 synthetic projects, 10,000 files in 2,040 package folders inside
`node_modules`: 171–185 ms per search (two runs).

Not verified: whole-drive or all-drive searches on this PC (deliberately not
run), real npm/pnpm/Yarn/Bun projects, file symbolic links, cloud-synced
projects, the 20,000-row limit, and the page by hand.

## M15 Storage & cache scan, AI history, old logs — 2026-11-10

Branch `feat/m15-cleanup-scan`. Desktop build (no compiler warnings in the new
or edited files) and CTest 8/8: `core_policy_and_counts`, `html_report_rendering`,
`core_cleanup_catalog` (94 checks), `backend_synthetic_fixtures` (12,650
assertions, 0 failures) and the four UI layout runs (100/125/150/200%, 352
scenarios each, 11 pages). core-debug 3/3; schema 21/21; `--smoke-test` exit 0.

Core (`tests/core_cleanup_tests.cpp`): catalog schema/version/provenance,
duplicate ids, empty catalog; every bad rule field (id, app, group per view,
provenance, missing/absolute/unknown-variable/traversal/empty-segment/unclosed
paths, system folders outside logs and report_only, `%ZERODAY_DATA%` misuse,
wildcard below a system folder, include/exclude globs, protected include names,
ages, owner names, report_only without guidance, history tier, Recycle Bin
rules); template expansion (separators, trailing slash, drive root, missing or
empty variables, wildcards kept); glob matching; protected names; age
boundaries; tier defaults; running-owner matching.

Backend: the built-in catalog loads valid (45 rules, no Grok entries); a JSON
catalog with unknown fields, wrong types, an unknown tier, a fractional age and
a traversal path is refused entirely, as is malformed JSON. A synthetic
environment (variables pointed at fixture folders under the test's temp
folder, a fake process list, a fake Recycle Bin) is scanned through the
controller: minimum age leaves out a new file, `settings.json` is counted as
protected, a real NTFS junction inside a cache is counted and not followed,
the cache of a "running" app is skipped with its process named and cannot be
selected, wildcard profile folders resolve, absent folders are "not present",
report_only is guidance only and refuses selection, the Recycle Bin hook size
is used, cache/regenerable rules are selected by default; history lists only
`*.jsonl` files with nothing pre-selected and age/text filters work; old logs
default to 30 days, this app's current log and a running app's log refuse
selection and "select all shown" skips them; the notification carries no
paths; every fixture file is unchanged afterwards; a cancelled scan reports
every rule as not measured; an empty catalog refuses to scan.

UI: the page is rendered with a prepared result (five rule states, history
and log rows including the current log) at all eight sizes, both themes and
four scales, with each of its three views inspected.

Benchmarks: none recorded; the synthetic scan finishes well inside the
backend test (whole backend run 21.6 s).

Not verified: a scan of this PC's real profile (deliberately not run), Windows
log folders in administrator mode, the Recycle Bin query on this PC, the MSIX
Claude desktop cache names (rule marked unverified), and the page by hand.

## M14 Duplicate finder — 2026-11-10

Branch `feat/m14-duplicates`. Desktop build and CTest 7/7 (UI runs cover 10
pages: 320 scenarios per scale; pages are now looked up by file name, not
index); core 2/2; schema 21/21.

Core: secret, empty and minimum-size file rules and their toggle; dependency,
tool and drive-root system folder rules; project markers; protected and
disposable paths; wasted bytes; every Smart select strategy, the full-tie
lexical break, protected copies and open findings never marked, keep-one
invariant, single copy.

Backend: a synthetic tree with two real duplicate groups (3 x 1 MiB and
2 x 200 KiB plus an NTFS hard link), a same-size/same-ends file that differs in
the middle, `.env` files, a `node_modules` copy, a code project copy, small and
empty files. Exactly two groups and five files are reported, waste keeps one
copy per group, every exclusion is counted, the hard link is reported and not
counted, keep-newest keeps the newest copy, removing the last kept copy is
refused with an explanation, swapping the kept copy works, marks clear, filters
work, a second run reuses cached hashes, turning off the secret rule adds the
`.env` group, and copies under AppData are found but never pre-selected.

Also fixed: the expanded sidebar's footer was clipped at 1000x700 once ten
pages existed; the navigation list now scrolls.

Not verified: whole-drive or all-drive runs on this PC, cloud placeholders, and
the page by hand.

## M13 Storage usage — 2026-11-10

Branch `feat/m13-storage-usage`. Desktop build without warnings, CTest 7/7
(UI runs now cover 9 pages and the three extra storage views: 288 scenarios per
scale); core 2/2; schema 21/21; `--smoke-test` exits 0.

Core (`core_tests`): extension categories (case, `.ts` as code, Downloads
installers, Windows folder and page file as System, no extension), bucket
boundaries at 1 KiB, 1 MiB, 100 MiB and 1 GiB, hard links counted once,
logical vs on-disk totals, cloud placeholder accounting, unreadable folder
marking totals incomplete, folder totals rolled up to ancestors, rebuilt paths,
bounded largest lists, unbounded category and bucket totals, children and
small-file folder ordering, and the file-ID set (5,000 IDs, duplicates, zero).

Backend: a synthetic tree with known sizes, an NTFS hard link, a 64 MiB sparse
file and a folder with an empty DACL. Totals match the tree exactly, the hard
link is counted once, size on disk is below file size, the locked folder is
listed as not counted and the result is marked incomplete; category, size
range, age and path filters, folder drill-down and Up, refusal of a missing
root, one walk at a time, and Reveal refusing a missing item. Benchmark: 10,000
files in 200 folders measured in 89 ms (warm cache, SSD).

Fixed during testing: `Format.date` used `Locale.ShortFormat`, which is not
defined inside a `.pragma library` script, so real dates in History, Dashboard
and notifications produced a script error. Found when the storage fixture posted
a notification in the UI test.

Not verified: whole-drive runs on this PC (tests walk synthetic folders only),
OneDrive placeholders and compressed files, Show in File Explorer, and the page
by hand.

## M12 HTML reports — 2026-11-10

Branch `feat/m12-html-reports`. Core build (`/W4`) and tests 2/2; desktop
build and CTest 7/7 (new `html_report_rendering`); schema tests 21/21;
`--smoke-test` exits 0.

`tests/report_tests.cpp` (portable core): exact HTML escaping, visible markers
for U+202E and control characters, U+FFFD for invalid and overlong UTF-8, valid
Unicode kept; whole-word case-insensitive redaction; severity policy (trust never
outranks a published match); byte and duration formatting; summary wording for
matches, review items, coverage gaps and cancelled scans. Golden snapshot
`tests/golden/report_synthetic.html` (update with `zeroday_report_tests
--update-golden`) plus checks for the CSP, no `http:`/`https:`/`//`, no
`<script>`, `<link>`, `<a>`, `@import` or `url(`, grouping order and dark/print
styles. Hostile names (`<script>`, quotes, `<img onerror>`, a 5,000-character
path, a right-to-left override, a `javascript:` logo) render as text. Redaction
removes the computer, user and profile-folder names everywhere. A 60,000-finding
report streams more than 40 MiB while peak working set grows by less than 16 MiB.

Backend: the saved synthetic file scan exports to HTML on a worker thread with
the complete native path, first/last seen, extension totals, drives and CPU; the
redacted export contains neither the Windows user name nor the computer name;
a non-local destination is refused. The golden report was also viewed in a
browser pane (layout check only).

Not verified: real reports opened and printed by hand in Edge/Chrome/Firefox, and
the new export dialog clicked in the running app.

## M11 Notifications, tray and background mode — 2026-11-09

Branch `feat/m11-notifications`. Desktop build without warnings, CTest 6/6; core
1/1; schema tests (version 6: known kinds and severities only, bounded title and
body, no path column). Core: pop-up policy for defaults, the 10 s gap and its
boundary, disabled kinds, minimum severity, quiet hours including wrap past
midnight and an exclusive end. Backend: notices stored and popped up, a second
pop-up within 10 s folded into the bell, disabled kinds kept without a pop-up,
text bounded to 120/500 characters, read state and preferences persisting across
a reopen, clear, close-to-tray only when a tray exists. `--smoke-test` starts
and exits with the new `QApplication`; `windeployqt` staged `Qt6Widgets.dll`.

Fixed during testing: the backend tests now keep `QSettings` in an INI file in
the fixture folder; before, preferences written by tests could not persist (no
organisation name) and would otherwise have gone to the developer's registry.

Not verified: the tray icon, its menu, Windows pop-ups and hide-to-tray on this
desktop (interactive).

## M10 Fast scan engine and resource governor — 2026-11-09

Branch `feat/m10-fast-engine`. Core build/tests and desktop build without
warnings; CTest 6/6 desktop and 1/1 core; schema tests pass (version 5).

- Core: resource plans for SSD, spinning disk, unknown disk, background
  priority, battery, minimum memory budget, Settings cap and a single-core machine.
- Backend: the existing fixtures (6 unique identities, 1 locked file, 5 hashed,
  hard link counted once, junction excluded, cancellation, repeat hashes) pass
  unchanged with the parallel pipeline; every one of 2,000 synthetic files is
  hashed exactly once; hash reuse covers all unchanged files and re-reads a file
  whose content and size changed; findings are added in batches with no reset and
  dispositions update one row in place.
- Benchmarks (this machine, files just written so they were in the OS cache):
  2,000 small files: 1 reader 1,326 ms, automatic 814 ms, reuse hit 777 ms.
  24 × 8 MiB files: 1 reader 1,434 ms, automatic 634 ms. Before this milestone the
  2,000-file scan took 2,143 ms. Cold-cache and spinning-disk runs were not measured.
- The UI test exposed that the offscreen test harness itself blocks the UI thread
  for up to ~0.9 s while capturing screenshots; stalls are now logged at info
  level and counted in Settings rather than treated as errors.

Not verified: a real whole-drive scan, HDD behaviour, and the Performance panel
by hand.

## M9 Administrator mode, database backup and installer upgrades — 2026-11-09

Branch `feat/m9-admin-mode`. Desktop build without warnings; CTest 6/6 (backend
440 assertions; four UI scales). Backend checks: a version-1 database is copied
to a `.bak` that keeps version 1 before migrating, no backup when nothing
migrates, Program Files detection rejects a lookalike `Program Files Evil`
folder, the current account is known. The UI test caught a broken binding in the
new Settings section (`parent` was the layout, not the panel); fixed before this
run. `ISCC` 6 compiled the updated installer script (output kept outside the
repository).

Not verified: the launch-time UAC prompt, declining it, "Restart as
administrator", and installer upgrade/repair/downgrade/per-user removal on a clean
VM. These need interactive runs and were not done.

## M8 Scan center, Dashboard and job runner — 2026-11-09

Branch `feat/m8-scan-center`. Results on this machine:

- Core tests: built-in profiles, check parsing, profile validation (blank, long,
  control characters, unknown checks), job planning order and explicit skips for
  a missing target or unavailable pattern engine.
- `python tests/test_schema.py`: 19 tests (schema version 4; jobs accept only
  read-only check kinds and known states; target checks need a target unless
  skipped; bounded profile names).
- Desktop build without warnings; CTest 6/6. Backend: constructing the app queues
  and runs nothing; bad/missing targets and unknown checks refused; a saved
  profile runs one file-system job on a synthetic folder to completion and is
  persisted; profile delete; a stale running job becomes `interrupted` on restart.
  UI: eight pages at every size, theme and scale; launch starts no scan or job;
  the file-system Start is disabled without a target.
- Fixed during testing: an empty job message was bound as SQL NULL and the insert
  failed; persistence failures are now logged.

Not verified: clicking through the Scan center and Dashboard by hand, and a real
Quick/Deep scan on this machine (tests use synthetic folders only).

## M7 false-positive fix and Mark as safe — 2026-11-09

Branch `feat/m7-false-positive-trust`. Commands and results on this machine:

- `./scripts/build.ps1 -Preset core-debug`: built; `core_policy_and_counts` passed,
  including dotted Windows names, `invoice.pdf.exe`, padded and U+202E names,
  startup/temp/macro rules and system-location detection.
- `python tests/test_schema.py`: 16 tests passed (schema version 3, one active
  trust per hash, note/hash/time constraints, trust leaves verdicts unchanged).
- `./scripts/build.ps1 -Preset desktop-release -QtRoot C:\Qt\6.8.3\msvc2022_64`:
  built without warnings; CTest 6/6 passed. `backend_synthetic_fixtures` covers
  trust across two paths with the same bytes, refusal to trust a published
  indicator match, rescan showing Trusted, revoke with retained history,
  export/import round-trip, foreign file refusal, changed content re-checked,
  and an offline Microsoft signature on `C:\Windows\System32\kernel32.dll`
  (read only). The four responsive QML runs (100/125/150/200%) passed.

Not verified: the new trust dialog, bulk selection, Trusted files panel and
VirusTotal dialog by hand in the running app; QML lint for this change; a real
whole-drive rescan confirming the reported WinSxS findings no longer appear.
Fixtures under `%TEMP%` showed the dotted DLL is still reported by the separate
temp-executable rule there, which is intended.


The entries below supersede the older initialization-only limits later in this
document. Current build: Qt 6.8.3 MSVC x64, Windows, native YARA-X C API 1.21.0.

- Desktop CTest: all four tests passed. Backend: **331 assertions, zero failures**.
  The two QML suites cover **448 page/size/theme/data combinations** plus **18
  response-dialog combinations**, 100% and 150% scaling, keyboard navigation,
  scrolling, narrow windows, plain-text handling and long paths. No QML warnings.
- Portable core built independently without Qt and passed CTest. All **13 Python
  schema tests** pass. Generated QML lint target passes. Git whitespace check
  passes; Git emits only expected CRLF normalization notices.
- Startup with the normal Windows Qt platform, launched from a different working
  directory using --smoke-test: exit 0, empty stderr, disposable database removed.
  No Qt platform-plugin dialog. App/runtime deployment includes the platform
  plugin and DirectX shader compiler dependencies.
- Synthetic filesystem tests: zero-byte, Unicode, multi-chunk, locked, repeated
  content, hard-link identity deduplication, exact sample vs vulnerable-driver
  roles, cancellation and terminal counters. No real user directory is scanned.
- Persistence: fresh schema 2, schema 1 migration/preservation, future-version
  refusal, interrupted scans, history/ignore/revoke/export/retention, physical-file
  and network links. An injected SQL trigger abort verifies report rollback and
  that unsaved reports cannot acquire persisted IDs.
- Browser/host: disposable Chromium metadata DBs, corrupt DB gaps, no cookie
  secrets in reports, host vs URL-path references, independent HSTS fingerprint,
  structured connection records/failed alternatives, separate Firefox cache,
  hosts/DNS protective blocks, malformed historical DNS XML, known driver hash
  distinction and offline file probe. Registry tests create/delete only a random
  HKCU Software/ZeroDayScannerFixture subtree.
- Patterns: both unchanged Candiru rules run in the real native engine. Inert
  zero-code PE headers/strings and public pattern fragments match; negative and
  six-pattern controls do not. Full digest/provenance, size/pruning gaps, remote
  root refusal, pre-read cancellation and DB persistence pass. No malware used.
- Network: synthetic contact/attempt/reference classifications and normalized
  SQLite records; actual controlled loopback TCP listener/established connection,
  process path/start time, UDP IPv4 and UDP IPv6 are observed through native
  IP Helper tables. Only loopback traffic is created. OS snapshot observations
  unrelated to the fixture are not printed, exported or persisted.
- Geo: longest-prefix lookup, invalid coordinate rejection, unknown/private/
  mapped-private/reserved exclusion and bundled outline parsing. Render captures
  cover network and finding pages at narrow/desktop sizes in both themes.
- Response: real operations only on disposable fixtures. Quarantine/decrypt/hash,
  restore/new-destination collision, explicit deletion, changed content/hash,
  protected paths, hard links, ADS, source/ancestor rename attempts, actual NTFS
  junction, confirmation mismatch, restricted vault/execute permissions,
  corrupted/failed copies, failed journal progress and interrupted stages pass.
  Windows symbolic-link creation is explicitly **skipped** because this token
  lacks the privilege; junction refusal is tested independently.

Logs: build/acceptance.log, build/core-validation.log, build/qmllint-final.log,
build/startup-smoke.stderr, build/desktop-release/Testing/Temporary/LastTest.log.
Screenshots: build/desktop-release/ui-captures-100pct and ui-captures-150pct.
These generated files are local outputs and ignored by Git.

Remaining qualification: full upstream behavioral fixture equivalence; structured
cache/LevelDB decoding and broader COM checks; egress monitoring and parser
isolation; long-running whole-drive memory/performance; physical full-disk/power
loss; hostile concurrent filesystem changes; PID churn/limited privilege; real
DNS-channel discovery and live browser schema variants; independent security and
assistive-technology reviews; clean-machine deployment, signing and public-release
licensing; Linux/Android GUI acceptance. Request/packet capture is not implemented.
This is a tested Windows development build, not a production-certified antivirus.

## Historical initialization checks

- Portable core MSVC build and CTest: passed (MSVC 19.51.36252.0, CMake 4.3.1,
  Ninja; one test executable exercises extension counts, history semantics and
  response-request gates). Command: `./scripts/build.ps1 -Preset core-debug`.
- Qt SDK install: passed with `aqtinstall` 3.3.0 installing Qt 6.8.3
  `win64_msvc2022_64` to `C:\Qt\6.8.3\msvc2022_64`. The kit size measured about
  1.91 GiB and includes `Qt6Config.cmake`, `qmake`, `qmllint`, and `windeployqt`.
- Qt desktop build and CTest: passed. Command:
  `./scripts/build.ps1 -Preset desktop-release -QtRoot 'C:\Qt\6.8.3\msvc2022_64'`.
- QML lint: passed with the generated `zeroday_scanner_qmllint` target after the dashboard/branding refresh.
- Runtime smoke: passed. `build\desktop-release\zeroday_scanner.exe -platform offscreen`
  started, created/migrated the local database, and remained running until the
  smoke test terminated it after startup. A normal Windows launch from
  `build\desktop-release` was verified after deployment by enumerating the visible
  process window titled `ZeroDay Scanner`. A modernized dashboard UI and local SVG
  brand assets were included in the same desktop release build. The earlier platform-plugin dialog was
  traced to an incomplete manual deployment that had `platforms\qwindows.dll` but
  lacked Qt 6.8 DirectX shader compiler files; rerunning `windeployqt` from the
  Visual Studio environment copied `dxcompiler.dll`, `dxil.dll`, and
  `vc_redist.x64.exe`.
- SQLite runtime bootstrap: passed. The app-created database at
  `%LOCALAPPDATA%\ZeroDayScanner\ZeroDayScanner\zeroday.sqlite3`
  reports `user_version=1` and contains the expected migration tables.
- SQLite migration and constraint tests: all 12 passed using existing Python in
  Kali WSL, including repeated-hash scan history and persisted extension statistics.
  Command: `wsl -d kali-linux --exec python3 /mnt/<drive>/<checkout>/tests/test_schema.py`.
- Git whitespace/patch check: passed with `git diff --check` on the initialized
  source files. Git repository initialized on `main`; no commit or remote created.

## Limits

Core tests use synthetic values and do not touch scan targets. Schema tests use
SQLite in memory. Runtime smoke validates application startup and database
bootstrap. The separate UI checks below exercise rendering and navigation. They do not yet
validate file response, map rendering, active capture, IOC/YARA matching, or
production security. The passive network view was implemented, but no active
network probing occurred. No quarantine or deletion occurred.

## Original artwork and responsive UI correction — 2026-11-07

- FFmpeg generated exact crops of the supplied logo sheet. Pillow pixel-difference
  checks confirmed both PNGs match their corresponding source rectangles exactly.
  Decoding the embedded PNG from each SVG produced byte-identical PNG files.
  SVGs are image containers, not vector tracings. The executable embeds the ICO
  made from the supplied icon; QML loads the original PNG crops directly.
- Desktop CTest now includes `responsive_qml_layout` and `responsive_qml_highdpi`.
  Both passed: 224 combinations each (448 total), covering seven pages, light/dark,
  empty/synthetic rows, and 360×640, 620×620, 800×480, 1049×700, 1050×700,
  1280×720, 1440×900, and 1920×1080 logical windows at 100% and 150% scaling.
- Assertions cover horizontal text bounds, wrapped text height, viewport width,
  hero action containment, navigation availability, disabled scan state, and
  scrolling to the page bottom. Keyboard Home/End and dropdown selection passed.
  Synthetic records include long paths, full hashes, and IPv6 endpoints. No real
  file scan, network snapshot, or file response is executed by these UI tests.
- Rendered screenshots were reviewed at narrow and desktop sizes in both themes;
  captures are under `build/desktop-release/ui-captures-100pct` and `ui-captures-150pct`.
  Tests use the Qt offscreen software renderer with installed Windows fonts.
- Final QML lint passed without warnings. Normal Windows-platform startup was
  separately verified by enumerating the process window titled `ZeroDay Scanner`;
  runtime stderr was empty. Build/deployment uses the same Qt 6.8.3 kit.

These checks establish the tested responsive layouts, not Android support, a full
screen-reader audit, scan performance, or security-feature acceptance.

## UI test platform-plugin startup correction — 2026-11-07

The reported dialog names `zeroday_ui_tests`. Earlier test startup relied on
CTest-supplied `QT_PLUGIN_PATH` to find `qoffscreen.dll`, while the application
deployment's `platforms/` directory contains only `qwindows.dll`.

The test runner now obtains plugin/QML locations from the configured Qt kit via
qmake at build time, selects offscreen/software rendering before constructing
QGuiApplication, and checks that the plugin can load before GUI startup. CTest
no longer supplies those paths. The ordinary app's runtime is unchanged.

Standalone `--check-startup` runs passed from a different working directory with
Qt paths removed from PATH and Qt environment variables cleared; a second run
also passed with deliberately conflicting plugin paths and `windows` selected
in the inherited environment. Both loaded QML, rendered a frame, exited 0, and
reported no stderr. Normal Windows application startup was independently
rechecked: its process owned a `ZeroDay Scanner` window with empty stderr.

## Professional interface system refresh, 2026-11-25

Scope: shared visual tokens and high-reuse QML presentation components only.
No scanner, collector, persistence or file-response behavior changed.

- `scripts/build.ps1 -Preset desktop-release -QtRoot C:\Qt\6.8.3\msvc2022_64`
  compiled the application and ran 16 CTest entries. Fifteen passed under their
  preset limits. `backend_synthetic_fixtures` completed without an assertion but
  exceeded the preset's 60-second timeout.
- The same backend fixture was rerun alone with a 240-second cap and passed in
  50.38 seconds. This records a test-harness timing limit, not a backend failure.
- The normal, 125%, 150% and 200% rendered QML layout suites all passed. Fresh
  captures are under `build/desktop-release/redesign-100pct`,
  `redesign-125pct`, `redesign-150pct` and `redesign-200pct`.
- `python tests/test_schema.py` passed all 27 schema checks.
- `python tests/test_ui_contrast.py` passed all 72 text/surface pairs. The lowest
  measured contrast was 4.94:1.
- The `zeroday_scanner_qmllint` target exited successfully. It still reports
  existing unqualified-access and unused-import warnings in older QML files;
  this refresh does not claim a warning-free lint baseline.

Visual review covered the Dashboard at 1280 x 800 in dark and light themes and
at 840 x 640 with collapsed navigation. The reviewed renders show no clipped
controls, horizontal overflow or missing primary actions. Windows Narrator and
manual native-window click-through remain outside this refresh's recorded checks.

The follow-up UI copy pass removed two stale claims: Scan Center no longer lists
implemented cleanup and package tools as unbuilt, and Settings no longer calls
Start with Windows planned. Profile start buttons and Windows health check
buttons now name the operation, while unavailable values use explicit text.

Screenshot-driven follow-up on 2026-11-25 addressed the light-theme Packages
layout and navigation shell. The sidebar now collapses below 1120 logical pixels,
reserves the scrollbar track outside navigation rows and switches the header to
its compact search control at the same boundary. Segmented controls wrap when
space is limited. Package scan status uses its own row below the action so long
coverage text cannot push or clip the button. The rendered matrix now exercises
1119 and 1120 logical pixels around the exact navigation boundary.
Both standard and 150% rendered suites passed after this change. The final
`zeroday_scanner.exe` was relinked after the running application released the
file, then its smoke test and the standalone offscreen startup check passed.

A later accessibility correction separated light focus teal from dark filled-
action teal and renamed the filled-control content token to avoid a Qt runtime
name collision. Fresh light-theme captures confirm white text on selected teal
segments and white thumbs on enabled teal switches. The standard rendered suite,
72-pair contrast calculation, startup check and application smoke test passed.
