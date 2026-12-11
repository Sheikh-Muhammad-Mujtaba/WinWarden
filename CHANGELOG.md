# Changelog

All notable changes to ZeroDay Scanner are recorded here, following
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow
semantic versioning once releases are tagged. The 2026-11-07 interface redesign
audit is kept in [CHANGELOG-UI.md](CHANGELOG-UI.md).

## [0.3.6] - 2026-12-11

## [0.3.6] - 2026-12-11

### Added

- Docker section in Storage & caches: lists containers, images (tags merged), volumes
  (with sizes and which are in use) and unused build cache through the Docker Desktop
  CLI. Quick selections for stopped containers, unused or all images, unused volumes
  and build cache. Removal needs a confirmation listing every item and a "can't be
  undone" acknowledgement; Docker itself refuses anything a container still uses, and
  running containers can't be selected.

### Changed

- Caches of running apps (Chrome, uv, Claude Code...) are now cleaned too: files the app
  has open are skipped and reported as in use. Temp no longer leaves out files from the
  last day; open files are skipped the same way.

### Fixed

- Setup now updates the installed copy instead of adding a second one. A copy outside
  `Program Files\WinWarden` (for example `D:\WinWarden`) is removed with its own
  uninstaller after confirmation, because the app runs as administrator and its folder
  must not be writable by standard users. "Start with Windows" is kept. The first page
  says which version is installed and what Setup will do.

## [0.3.5] - 2026-12-11

### Fixed

- Browser checks failed on databases locked by an open browser (a real run failed on
  an open Chrome profile). Like Zero Breach's `copy_locked`, the database and its
  `-wal`/`-shm`/`-journal` are copied into a private temporary folder (up to 1 GiB),
  read, then deleted and checked to be gone, because the copy holds cookie data.

- Duplicates offered program files of installed tools: on the owner's PC it removed
  `qmake.exe` from a Qt SDK as a copy of `qmake6.exe`. Executables and libraries
  (`.exe`, `.dll`, `.sys`, `.pyd`, `.node` and similar) are no longer offered unless they
  are in Downloads, Desktop or Temp, where duplicated installers are still found.
- Leftovers offered the settings of programs installed without a Windows install record:
  on the owner's PC it removed Antigravity's settings folders while Antigravity was
  installed in `AppData\Local\Programs`. Every folder there, and every top-level folder
  on a fixed drive that holds an uninstaller (`unins000.exe`, `uninstall.exe`,
  `MaintenanceTool.exe`), now counts as an installed app.

## [0.3.4] - 2026-12-11

### Fixed

- Storage & caches hid most reclaimable space on the owner's PC (about 40 GB found by
  hand against a few MB shown):
  - Caches of apps that are open (Chrome had 10 GB) are now sized and shown as
    "close the app and scan again", instead of skipped with no size. They still can't
    be selected while the app runs.
  - Report-only entries are now sized. They are still never selectable.
  - Each rule shows how much space its recent files hold when they are left out by its
    minimum age (Temp keeps files newer than a day).
- Storage usage shows the size of Windows' page, hibernation and swap files at a drive
  root, and how to change each one, instead of only counting them.

### Added

- Cache catalog version 3 (64 rules): report-only entries for Chrome's on-device AI
  model, Claude desktop's Cowork VM, WSL distribution disks and Docker Desktop disks,
  each with its safe way to free space. WinSxS stays unmeasured (`"measure": false`),
  because hard links shared with System32 would inflate a summed size.

## [0.3.3] - 2026-12-11

### Fixed

- Leftovers listed data folders of installed Microsoft Store / MSIX apps (for example
  Claude, ChatGPT/Codex and Python Install Manager), because only the classic
  Uninstall keys were read. Store packages registered for the current user now count
  as installed apps, matched by display name, product name and publisher.
- Leftovers no longer offer a folder that contains a directory on the PATH, since
  programs run from there (for example a Python, npm or Ollama folder).

## [0.3.2] - 2026-12-11

### Changed

- Sheikh Mujtaba is named as the publisher and copyright holder: in the setup, in
  Windows' Installed apps list, and in `WinWarden.exe` → Properties → Details. The
  setup links to the GitHub repository, its issues and its releases. The files are
  still not code-signed.

## [0.3.1] - 2026-12-11

### Fixed

- The taskbar-theme check that picks the light or dark tray and window icon read a
  wrong registry path (lost backslash escapes), so it always chose the dark-taskbar
  icon. The compiler warning C4129 pointed at it.
- README screenshots show the WinWarden branding.

## [0.3.0] - 2026-12-10

### Renamed

- ZeroDay Scanner is now **WinWarden**. The program is `WinWarden.exe`, installs to
  `Program Files\WinWarden`, and keeps its workspace in `%LOCALAPPDATA%\WinWarden`.
- Upgrading is automatic. The setup keeps the same product ID, so it upgrades an
  existing ZeroDay Scanner install and removes the old program folder and shortcuts.
  On first launch the app moves the old workspace (history, logs, registry backups,
  quarantine vault) and settings to the new name, and moves a "Start with Windows"
  entry if you had one. If the workspace can't be moved (a file is in use), the old
  folder stays in use and Settings says so; nothing is copied or split.
- Internal names that existing data depends on are unchanged: the C++ namespace,
  the database file name, stored finding-source IDs and the quarantine encryption label.

### Added

- Storage usage: Caches and temporary files and Logs types, sort by size, age or
  name, a minimum-size filter for the largest files, a read-only Empty folders list
  and a "Not scanned (protected)" list.
- Leftovers: a local installed-app history (migration 012; names, publishers and
  dates only, can be cleared) so apps uninstalled after the first scan are
  recognised with high confidence.
- Cache catalog version 2: 15 researched rules (Windows internet cache, thumbnail
  cache and Delivery Optimization as report-only, per-user error reports, Chrome
  and Edge site offline data, Opera, Vivaldi, Discord, Slack, Teams classic,
  Spotify, Steam web cache, Go build cache, C/C++ IntelliSense cache).

### Changed

- Version 0.3.0 in CMake, the installer, the executable's version resource (which
  still said 0.1.0) and the in-app labels. The README was rewritten around
  installing, using and building the app.
- Storage usage and Duplicates no longer scan Windows, Program Files,
  ProgramData, drive-root system folders, per-user Programs/WindowsApps or any
  installed app's folder, and skip page, hibernation and swap files. Skipped
  locations are reported as not scanned. Starting a measurement inside one of them
  is refused with the reason.

### Fixed

- Duplicates skipped the whole user profile when it held a stray `package.json`
  (left by running `npm install` in the home folder), treating it as one code
  project. Drive roots, the Users folder and the profile are never code projects
  now. Hidden tool folders directly in the profile (`.cache`, `.local`, `.claude`,
  ...) are skipped as tool data, like AppData. Coverage lines say "1 folder", not
  "1 folders".
- The `backend_synthetic_fixtures` CTest limit is 180 s; it took about 60 s locally
  and timed out on the slower GitHub Windows runner.
- Quit now ends the whole app. Choosing Quit in the close dialog only closed the
  window, and shutdown then waited without limit for background work, so
  `zeroday_scanner.exe` could keep running with no window. Quit now asks every
  scan, check, measurement and removal batch to stop, and ends the process after
  an 8-second grace period if a worker has not reached a safe point. A running
  Windows repair or image backup still blocks Quit, as before.
- Collapsed-sidebar icons were squeezed into a 16-pixel slot; badges could stack
  on top of each other in rows and wrapping groups; button labels sat above their
  icons and, in wide buttons, far from them. The layout test now detects
  overlapping items.

- Refined the shared Qt Quick interface system for the current 17-page desktop
  app: quieter neutral evidence surfaces, teal reserved for primary action,
  selection and focus, stronger page-title hierarchy, consistent statistic-card
  icon fields, a denser sidebar and a Dashboard led by the latest saved scan.
  Added `DESIGN.md` and a persisted project design system. Existing feature flows,
  themes, branding, reduced motion and evidence language remain intact.
- Corrected stale interface copy that described implemented cleanup and startup
  features as planned. Scan profiles and Windows health checks now use explicit
  action labels, and missing dates or measurements say `unknown` or
  `Not available` instead of showing an ambiguous dash.
- Stabilized medium-width navigation and package scanning layouts: the sidebar
  collapses before it competes with evidence content, its scrollbar has reserved
  space instead of overlaying selected rows, the full header search appears only
  at the expanded-navigation width, segmented controls can wrap, and package
  scan status now sits below its action instead of clipping beside it.
- Split focus/data teal from filled-action teal so selected controls and primary
  buttons always use white content on a measured dark background. Simplified the
  title bar by keeping Search and Limited mode icon-only until 1400 logical
  pixels and hiding the repeated product name below the sidebar breakpoint.
- Closing the main window now always asks whether to keep the app available in
  the Windows notification area or quit; background mode is offered only when a
  tray is available, and an active Windows repair still blocks closing.
- Replaced batch-selection switches with square checkboxes across custom scans,
  findings, cleanup, storage, duplicate, dependency-folder and leftover views.
  Persistent on/off preferences remain switches. History now filters by outcome
  and sorts by time or finding count.
- Added a C++ directory hierarchy over the bounded in-memory inventory preview;
  the Files page now provides an expandable, virtualized folder tree that filters
  the file list without walking the filesystem from QML. Findings can be scoped
  to the loaded saved scan or the current scan by stored scan identity.
- Added a guarded, user-started Windows image-backup workflow under System health.
  It lists separate writable destination drives, shows and revalidates a fixed
  `wbadmin.exe start backup -allCritical -vssCopy` command, requires administrator
  mode and explicit acknowledgement, streams bounded output, and prevents closing
  the app while Windows is backing up. No real backup or restore was run.

## [0.2.0] - 2026-11-10

Unsigned development pre-release containing milestones M7–M24 and the Windows part of M6.
Version bumped from 0.1.0 in CMake, the resource file, the installer and in-app labels.

### Added

- **Windows packaging refresh** (M6, Windows part): `docs/THIRD_PARTY.md` (Qt modules and
  LGPLv3 obligations, SQLite, MSVC runtime, upstream Apache-2.0/CC0/rule licences, optional
  YARA-X) shipped as `THIRD-PARTY-NOTICES.md` with a Start menu shortcut; `package.ps1` and
  `installer.ps1` take the version from `CMakeLists.txt`, the package drops the unused ODBC,
  PostgreSQL and Mimer Qt SQL drivers, and the installer script documents that the app creates
  no scheduled task. Unsigned; installer compiled but not run; Linux/Android/Apple still open.
- **UI polish** (M24): a themed title bar replaces the white Windows caption, with round
  minimize, maximize/restore and close buttons, the app name, breadcrumb, a search box
  with a Ctrl K hint, the theme toggle, Limited mode and notifications in one row. A native
  event filter keeps drag, double-click maximize, resize borders, Aero Snap and the
  maximize-button hit test for Windows 11 snap layouts, and sizes the maximized window to
  the work area. The command palette is fuzzy and grouped (Recent, Pages, Actions, Scans,
  Settings) and Ctrl+K works from a text field. New Compact density setting; tighter
  sidebar, card and gap sizes; Windows paths use backslashes everywhere; the person icon
  moved to Settings > About. Offscreen smoke-test crash traced to the missing
  `qoffscreen.dll` in the deployed `platforms\` folder (not an app defect).
- **System repairs and guided repair** (M23): a separate Repairs section on the
  System health page with four allow-listed repairs (DISM `/RestoreHealth`, with an
  optional validated local `/Source` plus `/LimitAccess`; `sfc /scannow`; `chkdsk X: /f`
  and `/r`), each behind a confirmation that states the exact command, what it changes,
  time, Windows Update contact, restart scheduling with the `chkntfs /x` cancel
  instruction and whether it can be stopped. Repairs have no Stop (chkdsk only before
  it starts checking), no time limit, and the window and tray Quit stay open while one
  runs. A guided wizard runs CheckHealth, ScanHealth, RestoreHealth only if needed,
  `sfc /scannow` and a re-check, one click per step, with a summary. Migration 011
  adds the repair result kinds (schema version 11). Real repairs are not yet run on a VM.
- **System health checks** (M22): a System health page (new System group) that
  runs four read-only Windows checks from a fixed allow-list: DISM
  `/CheckHealth` and `/ScanHealth`, `sfc /verifyonly`, and `chkdsk X:` with no
  repair switches. Needs administrator mode; in limited mode the buttons are
  disabled with a "Restart as administrator" option. Programs start by absolute
  System32 path with no shell; output (UTF-16 or code page) streams live with
  parsed progress, can be copied, and is saved to an app-owned log file per run.
  Stop is offered because the checks are read-only. Results are worded as the
  tool states them and exit codes are read as documented. Runs are listed in
  history (migration 010, schema version 10). Repairs are not included yet.
- **Watched folders** (M21): an optional Watched folders page (off by default;
  migration 009, schema version 9). `ReadDirectoryChangesW` feeds a bounded,
  de-duplicated, debounced queue that ignores partial downloads and temporary
  files; settled new and changed files go through the existing read-only file
  check (hash, rules, published indicators) and their findings are saved as
  usual. Lost notifications, a full queue, locked files and resuming after Pause
  all are shown as a coverage gap with a "Check folder now" rescan. Counts-only
  notifications; never any automatic action on files; not real-time protection.
- **Schedules** (M20): a Schedules page and in-app scheduler for read-only scan
  profiles (daily, weekly days, every few hours) with idle, AC-power and
  full-screen conditions and a missed-run rule; next-run policy in the portable
  core, tested across DST. Results are stored (migration 008) and notifications
  show counts only. Optional "Start with Windows" per-user entry from Settings
  (off by default, confirmation first, limited mode, minimized to the tray),
  removed by the uninstaller.
- **Batch removal** (M19): the remove buttons of Storage usage (new file picks),
  Duplicates, Storage & caches (caches, AI history, old logs), `node_modules` and
  Leftovers open one shared confirmation popup listing every item with its full
  path, the count and total size. The Recycle Bin is the default (through
  `IFileOperation`, refused rather than turned into permanent deletion when the
  shell cannot recycle); "Delete permanently" needs a separate "I understand this
  cannot be undone" acknowledgement; drives without a Recycle Bin are flagged and
  their items skipped unless permanent delete is chosen. Items run one at a time on
  a worker thread with progress and stop, each revalidated through handles just
  before acting (size, time, hash for duplicates plus a byte-for-byte compare with
  the kept copy, no links or hard links, inside the confirmed root, not protected).
  Folders are removed without following junctions or links. Leftover registry keys
  are exported to a verified backup first and can be restored. A new
  `cleanup_batches`/`cleanup_actions` journal (schema version 7) records every item
  and is recovered after a crash without repeating anything. Packages keep per-file
  quarantine; whole-package removal is not offered.
- **Package scanner** (M18): a new Packages page in the Scan group statically
  checks npm packages, Python packages, editor extensions and project install
  scripts for install-time execution, decode-then-execute code, credential access
  with network egress, native drops, `.pth` execution, obfuscation and
  typosquat-like names. Nothing is run, installed, removed or looked up online.
  Heuristic results are "needs review" (never above medium); only an exact match
  in the offline list is high, and the bundled list is synthetic test data.
  Medium and high results become findings that can be reviewed and quarantined
  per file. See `docs/PACKAGE_SCANNER.md`.
- **Uninstalled-app leftovers** (M17): a new Clean up page lists folders under
  Program Files, ProgramData and AppData, software registry keys, orphan
  uninstall entries and broken startup entries that no installed app owns, each
  with a High, Medium or Low confidence and the reasons. Registry keys are only
  read; Windows, Microsoft, driver and shared-runtime names and anything a
  service, startup entry, installed app or running program references are not
  offered. Marks are kept in a C++ model and nothing is pre-selected; removal
  stays disabled until the batch removal update.
- **node_modules finder** (M16): a new Clean up page finds top-level
  `node_modules` folders (and, if you turn it on, `.next`, `.nuxt`, `.turbo`,
  `.parcel-cache`, `__pycache__`, `.pytest_cache` and `.mypy_cache`) in a
  folder, a drive or all fixed drives. Each folder shows its project, size,
  lockfiles, package manager, last change and warnings (no lockfile, no
  `package.json`, pnpm's shared store). Junctions and links are never followed
  and hard-linked files are counted once. Folders of installed apps can't be
  marked; nothing is marked for you; removal arrives with batch removal.

- **Storage & caches** (M15): a new Clean up page measures Windows temp, the
  Recycle Bin, browser caches, VS Code/Cursor/Windsurf, Claude and Codex caches
  and package-manager caches from a versioned rule catalog
  (`assets/cleanup/rules.json`, validated at load). Caches of an app that is
  running are skipped and say so. An AI history tab lists Claude Code and Codex
  session files by name, folder, size and date (never their contents) with
  app, age, size and text filters; an Old logs tab lists Windows, app and
  ZeroDay Scanner logs with an age filter (30 days by default), and this app's
  current log can never be selected. Large items such as Ollama models and
  WinSxS show guidance only. Caches are selected by default, history and logs
  never; nothing is removed yet: removal arrives with batch removal.

- **Duplicates** (M14): find files with identical contents in a folder, a drive
  or all fixed drives. Secrets, dependency folders, whole code projects and
  system/app folders are skipped by default (each can be turned off), as are
  files under 64 KiB. Hard links are shown as one file, not as duplicates. Each
  copy has a Keep/Remove switch and every group always keeps one copy. Smart
  select can keep the newest, the oldest, the shortest path or a copy in a
  preferred folder, or remove copies in Downloads/Desktop/Temp first; it never
  marks copies in protected places or with a finding to review. Nothing is
  removed yet: removal arrives with batch removal.

- **Storage usage** (M13): a new page measures a drive or folder and shows the
  largest files (filter by type, size range, age or path), a folder drill-down,
  totals for 11 file types and 5 size ranges, and the folders with the most small
  files. It reads only names, sizes and dates; files are never opened or changed.
  Size on disk is shown next to file size, hard-linked files are counted once,
  cloud-only files are not downloaded, and folders that could not be read are
  listed with the total marked incomplete. Rows open in File Explorer or copy
  their path. Results are kept until the app closes.

- **HTML reports** (M12): Review → Export report now offers a single-file HTML
  report (JSON is still available). It lists the scan, this computer (Windows
  edition and build, CPU, memory, drives, graphics), a plain-language summary,
  every loaded finding with its complete path, SHA-256, size, evidence, rule,
  indicator source, first/last seen and your decision, coverage, file-type
  totals or network observations, and quarantine/restore/delete actions. It has
  no scripts, links or online content, a strict Content Security Policy, light,
  dark and print styles, and an option to hide the computer and user names
  everywhere, including inside paths.

- **Notifications** (M11): a bell in the header lists finished scans, items to
  review, published-indicator matches, failed checks and file-action results
  (schema version 6). Windows pop-ups come from a notification-area icon and can
  be limited per event type, by severity and by quiet hours; pop-ups closer than
  10 seconds are folded into the bell, and they show counts, never file paths.
- Notification-area icon with Open, Start quick scan, Stop all checks and Quit,
  and an optional "keep running when the window is closed" setting (off by default).

- **Faster scanning** (M10): files are hashed by several readers in parallel,
  sized automatically from CPU cores, free memory, battery state and whether the
  target is an SSD or a spinning disk. Folder listings use `FindFirstFileExW`,
  database statements are prepared once per scan, and unchanged files can reuse
  an earlier hash (schema version 5). Deep scans always re-read every file.
- Settings → Performance: detected hardware, the automatic plan, a maximum
  reader count, the hash-reuse switch, and a count of moments the window was
  unresponsive.

### Fixed

- Storage usage rows could intermittently overflow the window at large text scales when a
  path had no break points; rows now bind their width directly like the cleanup rows.
- Dates in History, the Dashboard and the notification list raised a script
  error (`Locale is not defined`) instead of showing; the shared date formatter
  now works inside its library script.

### Changed

- The sidebar navigation scrolls when the window is too short for every page,
  and keyboard focus keeps the focused page visible.

- The findings list adds new results in batches instead of rebuilding the whole
  list for each finding, which removes the lag during large scans.

- **Administrator mode** (M9): the app asks for administrator rights through
  UAC when it opens. Declining keeps it in a labelled *Limited mode* with a
  "Restart as administrator" button; Settings can turn the question off and
  `--no-elevate` skips it once. DLL search excludes the current directory.
- The database is copied to `zeroday.sqlite3.v<old>-<time>.bak` before any
  schema upgrade; the upgrade is refused if the copy fails.
- Installer upgrade handling: upgrade, same-version repair, confirmed downgrade,
  removal of an earlier per-user copy, and cleanup of previous Qt plugin folders.

### Changed

- The installer now installs per-machine in Program Files and asks for
  administrator rights (needed so an elevated app cannot be altered by other
  programs running as the user).
- The header's person icon (there are no accounts) is replaced by the
  administrator/limited-mode control and a workspace menu.

- **Scan center** (M8): Quick, File system, Deep and Network scans plus custom
  check selections that can be saved as profiles. Checks run one at a time from a
  queue with cancel, and every result is stored (schema version 4). Nothing runs
  until Start is pressed; checks left unfinished when the app closes are shown as
  interrupted.
- **Dashboard** replaces Overview: last-scan summary from saved data, one-click
  Quick/Deep/Network scans, counts for findings, saved scans, trusted files and
  running checks, recent scans, and the live check queue.
- Grouped sidebar (Scan, Results, Records, Settings) and "Start …" scan commands
  in the Ctrl+K palette. Pages are opened by name, not position.

- **Mark as safe** (milestone M7): trust a finding's exact content (SHA-256)
  with an optional note. Later scans still record the file and the rule that
  fired, but list it as *Trusted* instead of needing review, on any path where
  the same bytes appear. Changed content is checked again.
- Bulk "Mark selected as safe" on the Findings page, through a confirmation
  dialog that lists every path and hash.
- Settings → Trusted files: list, revoke, export and import (JSON, version 1).
- "Look up on VirusTotal" opens the hash in the user's browser after a
  disclosure; the app itself never contacts VirusTotal.
- Offline catalog-signature verification for Windows files
  (`src/platform/file_signature.*`), recording the signer as evidence.
- Schema version 3 (`003_trust.sql`): `trusted_content`, one active entry per hash.
- New rules: `padded-double-extension` and `bidi-control-in-launchable-name`.

### Changed

- The double-extension rule now applies only to types a person opens directly
  (`.exe`, `.scr`, `.bat`, `.js`, `.vbs`, `.ps1`, `.hta`, `.lnk`, …) and only when
  a document/media extension sits directly before the real one. `.dll` and
  `.sys` are no longer flagged, which removes false positives such as
  `C:\Windows\WinSxS\…\Windows.Data.Pdf.dll`.
- Name-only heuristics on Microsoft-signed files in WinSxS, System32, SysWOW64
  and servicing are recorded as *Info* instead of *Medium*.
- File-name heuristics moved to the portable core (`src/core/file_rules.*`)
  with unit tests. Heuristic rule version is now 3.
- Saved filesystem reports now show the rule id instead of the extension.
- `scripts/build.ps1` adds the Visual Studio Installer folder to its own
  process PATH so `VsDevCmd.bat` can find `vswhere.exe`.

### Security

- A published spyware or vulnerable-driver indicator match can never be marked
  safe; if trusted content later matches one, it returns to review with a warning.
