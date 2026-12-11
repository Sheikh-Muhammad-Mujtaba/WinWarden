# ZeroDay Scanner implementation plan

Created: 2026-11-07 (Asia/Karachi)
Stack: C++20, Qt 6 Quick/QML, CMake, SQLite.
Initial target: Windows x64. Linux desktop and Android follow in separate gates.
Reference: https://github.com/interplains/zero-breach
Reviewed reference commit: `1c7e9b6df81ea45982ec7d0f4fb607ffbbd55e00` (version 0.1.8).

## Implementation checkpoint — 2026-11-07

Implemented in the Windows development build:

- Automatic local-drive discovery and explicit whole-drive/folder selection.
- Bounded traversal, junction/cloud-placeholder exclusions, native identity
  deduplication, complete hashes, batched SQLite writes, cancellation and coverage.
- Bundled 405-indicator feed; boundary-aware domain/IP matching; exact sample
  versus vulnerable-driver hash classifications.
- Per-user COM in both registry views and HKCU/HKLM Run/RunOnce inventory;
  Chromium/Firefox metadata, bounded storage and exact HSTS fingerprint checks;
  hosts configuration, passive Windows DNS cache and retained DNS events;
  fixed HW.sys checks and bounded registry target hashes/offline trust metadata.
- Saved reports, JSON summary export, detailed hash recurrence, reversible ignore,
  selected-scan metadata removal with recovery protection, persistent appearance.
- Native background TCP/UDP IPv4/IPv6 snapshots, process creation/path correlation,
  IP findings and observed process-to-endpoint paths.
- Explicit Windows quarantine/restore/delete, user-bound encrypted vault, restricted
  objects, stable handles/parent locks and journal recovery. Restore uses a new
  path with restricted permissions; original ACLs are not restored.
- Offline map with imported IP-prefix locations, provenance and unknown/private
  exclusions; native YARA-X 1.21.0 with both pinned research rules and strict limits.
- Clean-folder Windows packaging script, dependency notices, SBOMs and manifests.

Remaining: full upstream fixture parity, deeper browser/COM analysis, optional
request telemetry, extended performance/security qualification, clean-machine
release acceptance/signing/licensing and Linux/Android packaging.
This checkpoint does not claim all M0–M6 acceptance gates are closed.

## Product outcome

A local GUI for evidence-based spyware indicator checks, file inventory, historical
hash matching, user-controlled file response, and process/network investigation.
The name is a product name, not a guarantee to discover unknown zero-day exploits.
The source repository is a Python read-only scanner. This project is a C++ port
with separately designed response and network capabilities; it is not an upstream
release and is not endorsed by upstream research organizations.

## Initialization deliverables

- [x] Project folder, Git repository, CMake targets/presets, and build helper.
- [x] PLAN.md, AGENTS.md, architecture and upstream feature matrix.
- [x] Portable evidence/disposition/counting types with core tests.
- [x] Versioned SQLite schema and constraint tests.
- [x] Qt application/bootstrap and responsive QML shell source.
- [x] Read-only folder inventory source with streaming SHA-256, extension counts,
  local hash history lookup, cancellation, and QML progress/results models.
- [x] Install Qt 6.8.3 MSVC x64 SDK and compile, lint, launch-smoke the GUI.
- [x] Replace recreated branding with FFmpeg crops of the supplied logo; embed
  the original pixels in SVG and generate the Windows executable icon.
- [x] Reflow hero/cards/data rows and compact navigation; add rendered resize,
  scrolling, keyboard, and high-DPI regression checks for all seven pages.
- [x] Make the UI test runner initialize its own headless Qt runtime and check
  plugin availability before GUI startup, independent of CTest environment paths.
- [x] Verify the compiled worker with disposable empty, Unicode, locked,
  multi-chunk, hard-link, recurrence and cancellation fixtures.
- [x] Implement IOC/rule collectors; full upstream fixture equivalence remains open.
- [x] Enable Windows file response after synthetic safety/recovery tests; broader
  security and physical power-loss qualification remain open.
- [x] Collect passive network observations, communication paths and offline maps.

See docs/VERIFICATION.md for measured checks. Checked source deliverables do not
imply production security certification. Synthetic filesystem and response fixtures
pass; full upstream parity and extended hardware/performance qualification remain open.

## User-requested features

### 1. Accessible, responsive GUI

Dashboard, scan setup/progress, files, findings, network, quarantine, history,
and settings. Resizable desktop layout, compact navigation at narrow widths,
keyboard navigation, high-DPI scaling, light/dark modes, semantic severity text,
screen-reader labels, and reduced animation. A standard user can start and review
a scan without a terminal. Detail views retain full copyable paths and provenance.
Use paged/virtualized Qt models; do not put millions of findings into QML arrays.

### 2. Existing scanner feature parity

Port browser discovery/artifact reads, boundary-aware domain/IP matching, hashes,
Windows host checks, evidence grading, coverage accounting, JSON export and optional
Candiru file patterns. Preserve metadata-only cookie queries and local-path guards.
Keep known legitimate vulnerable-driver matches separate from spyware samples.
Use fixtures to compare each ported module with the pinned Python implementation.
The upstream `--deep` full persistence sweep is not implemented and is not counted
as existing functionality. See docs/UPSTREAM_PARITY.md.

### 3. Advanced filesystem inventory and progress

Modes: quick IOC scan, standard IOC scan, and custom filesystem inventory/scan.
Let users choose local roots and limits. Extensions include `.exe`, `.dll`, `.sys`,
`.bat`, `.cmd`, `.ps1`, `.js`, `.vbs`, `.xls`, `.xlsx`, `.xlsm`, `.doc`, `.docm`,
`.pdf`, archives, and all other/no-extension entries. The extension is a category,
not proof of file format or malware. Optional header sniffing is labeled separately.

Show discovered, completed, hashed, bytes read, skipped, failed, pending, elapsed,
current phase, and per-extension totals. Define "completed" as the configured
checks that actually finished, not merely a file that was enumerated. Hash only
according to the selected scope and limits; do not silently exclude documents.
Avoid double counting overlapping roots and duplicate file identities. Preserve
counts after cancellation. Directory errors get coverage records even when the
number of inaccessible child files is unknowable. Report archive entries separately
from physical files; bounded archive/macro/content analysis is a later feature.
Use indeterminate progress during discovery; calculate percentages only with a
known denominator. Do not invent an ETA before there is enough measured work.

### 4. File fingerprints and local history

Compute SHA-256 over the complete bytes of each eligible file finding; record hash
unavailability/change/read failure instead of emitting a partial digest. Store
content identity separately from path, scan observation, evidence, and disposition.
All findings also have stable IDs; non-file findings use normalized evidence
digests for deduplication, never a fabricated file hash.

On repeat scans, lookup the SHA-256 and show first seen, last seen, previous paths,
count, prior evidence, current indicator match, and prior user decisions. An existing
digest alone means seen before. Re-evaluate updated rules and preserve provenance
and version; do not turn the database into a self-reinforcing blacklist.
Ignore can apply to an observation or an explicit content-hash/rule scope with
optional expiry. It never changes the evidence or removes the underlying history.
Expose retention/purge/export settings; no cloud synchronization by default.

### 5. Quarantine, restore, permanent delete, ignore

Supported only for a specific actionable local file, never a generic browser DB,
network endpoint, registry entry, or entire directory. A browser artifact finding
does not justify deleting its History/Cookies database.

- **Ignore:** reversible scoped suppression with reason, time, and optional expiry.
- **Quarantine:** restricted app-owned vault, opaque non-executable stored content,
  original path/file identity/hash/metadata in SQLite, and verified restore.
- **Restore:** user-selected safe destination, verification, and collision refusal.
- **Permanent delete:** exact file/hash confirmation; no automatic/bulk operation.
  It removes the filesystem entry and cannot promise secure erasure on SSDs/backups.

Eligibility is rechecked at action time using open handles and stable OS identity.
Reject remote/reparse/symlink/hard-link ambiguity, protected files, changed content,
and insufficient privileges. Never take ownership, kill processes, bypass protection,
or schedule silent boot-time deletion. Tell the user when a file cannot be acted on.
Use a journal/state machine: prepared -> verified copy -> committed quarantine ->
source removed -> complete, with failure/recovery states. Exact state naming and
durability boundaries must be specified and tested before enabling the service.
Copy before removal when needed, verify it, persist recovery metadata, and recover
after interruption or full disk without losing the only valid file copy.
The portable core policy is only a domain check. The Windows response service
implements the handle-based mutation boundary; see docs/RESPONSE_SECURITY.md.

### 6. Network connections, listeners, requests, and communications

Start with passive local OS socket inventories. Windows: IPv4/IPv6 TCP/UDP owner-PID
tables using IP Helper APIs; Linux: permitted local `/proc`/netlink data; Android:
only permitted app/platform information, explicitly marking visibility restrictions.
Show listening ports separately from outbound/inbound connection observations.
Include PID/process identity, protocol, local/remote address/port, state, first/last
seen, source, collection time, and any permission/staleness limits. Avoid attributing
a reused PID to an old connection. UDP and absent records have visibility limitations.

Flag only with a documented IOC match or explainable rule. Do not classify all
open ports, private listeners, encrypted traffic, or unfamiliar countries as threats.
Counts of bytes/requests require actual telemetry; socket polling cannot supply them.
An initial snapshot can miss short-lived connections and is not a traffic history.

Request-level events are a separate opt-in milestone: assess ETW/event providers or
packet metadata with bounded buffers, user consent, and documented capture privileges.
HTTPS full URLs/headers/bodies are normally unavailable without interception, which
is outside the initial scope. Do not fake request content from IP/port pairs.
Never send probes or contact suspect endpoints to validate a finding.

### 7. Graph and geographic map

Primary view: local process -> socket -> remote endpoint/domain communication graph,
with timeline, filters, edge counts, and links to findings. Layout uses real observed
data. A world map is an optional secondary view using a user-provided licensed offline
IP-geolocation database. Coordinates are approximate infrastructure locations, not
the attacker's location. Unknown/private addresses remain in a separate category.
No online map tiles, IP lookups, DNS, or geolocation requests by default. Endpoint
counts are not request counts. No invented points or animated fictional traffic.

### 8. Duplicate file finder (planned 2026-11-09, not implemented)

Find byte-identical files inside one chosen folder, one drive, or all local fixed
drives, let the user choose which copies to keep, and offer a "Smart select"
that pre-selects removal candidates by an explicit, visible rule.

**Detection pipeline (read-only, bounded background worker):**

1. Reuse the existing traversal: same reparse/junction, cloud-placeholder,
   remote-path and protected-location exclusions; never hydrate OneDrive files.
2. Group by exact size; drop singleton sizes. Skip 0-byte files and files below a
   user-set minimum (default 64 KiB) so results stay useful.
   Default exclusions (shown in the UI, each toggleable):
   - Secrets/config: `.env`, `.env.*`, `*.pem`, `*.key`, `*.pfx`, `id_rsa*`,
     `.npmrc`, `.pypirc`, `credentials*`.
   - Dependency/build trees: `node_modules`, `bower_components`, `vendor`,
     `.venv`/`venv`, `__pycache__`, `.next`, `.nuxt`, `.turbo`, `.gradle`,
     `target`, `bin`/`obj` beside a `*.csproj`, `dist`/`build` inside a project.
   - Whole code projects: any folder holding `.git`, `package.json`,
     `pyproject.toml`, `requirements.txt`, `Cargo.toml`, `go.mod`, `pom.xml`,
     `build.gradle*`, `*.sln`, `*.csproj` or `CMakeLists.txt` is skipped as a
     unit, because identical files across projects are normal and needed.
   - Tool/app data: `.git`, `.svn`, `.idea`, `.vscode`, `AppData`, Program Files,
     Windows. Excluded counts appear in coverage as "excluded by rule".
3. Collapse entries with the same volume serial + NTFS file ID: they are hard
   links to one file, not duplicates, and removing one frees no space. Show them
   in a separate "hard-linked" note, never as reclaimable.
4. Partial fingerprint (first and last 64 KiB) to discard most non-matches cheaply.
5. Full streaming SHA-256 with the existing hasher. Reuse a prior complete hash
   only when volume, file ID, size and last-write time all still match.
6. Before any action, compare the candidate byte-for-byte with the kept copy;
   SHA-256 equality is the grouping key, the byte comparison is the action gate.

Unreadable, locked, changed-during-scan and cancelled entries are coverage gaps,
not "unique". Counts: groups, files, wasted bytes = sum(size) - size of one kept
copy per group. Label reclaimable space as an estimate (compression, dedup
volumes, Recycle Bin quotas and shadow copies change real savings).

**Review UI (`qml/pages/DuplicatesPage.qml`, presentation only):** paged/virtual
group list sorted by wasted bytes; each group shows full path, drive, size,
created and modified times, and a keep/remove toggle per copy. Filters by drive,
folder, extension and minimum size. Keyboard-operable, text labels, no colour-only
state. The keep/remove state lives in a C++ model, never in QML arrays.

**Smart select (pre-selection only, never executes anything):**

- Strategies: keep newest modified (default the user asked for), keep oldest,
  keep shortest/simplest path, keep copy inside user-ranked "preferred folders",
  prefer to remove copies in Downloads/Temp/Desktop.
- Tie-breakers are deterministic and shown (modified time, then created time,
  then preferred folder, then shortest path, then lexical path).
- Explain the timestamp caveat in the UI: copying often preserves modified time
  and resets created time, so "newest" may not be the original.
- Core invariant enforced in `src/core`: every group keeps at least one copy;
  the model rejects a selection that would remove all copies.
- Never pre-select files in protected system/application locations, inside
  `.git`, package/vendor trees, or app data, or files with an open finding;
  such copies can only be chosen manually with a visible warning.

**Removal action (shared confirmation popup, used by §8, §9 and §11):**

- The popup lists every selected item (scrollable, full paths), the count and
  total bytes, and has a **"Delete permanently (skip Recycle Bin)"** checkbox,
  unchecked by default. Checking it reveals a second required acknowledgement
  ("I understand this cannot be undone") before the button enables.
- Unchecked: move to Recycle Bin via `IFileOperation` with recycle flags.
  Checked: handle-based delete through the response service. Quarantine stays
  available for single files.
- Items run one at a time with progress and cancel. Each is revalidated right
  before acting: same identity, same hash, not a reparse point/hard link, not
  protected, and (for duplicates) the kept copy still exists with identical
  bytes. Changed items are skipped and listed in the result summary.
- Volumes without a Recycle Bin (some removable drives) are flagged in the popup;
  those items need the permanent checkbox or are skipped. Nothing silently
  falls back to permanent deletion.

### 9. Storage cleanup: trash, caches and AI/dev tool data (planned 2026-11-09)

Scan for space that can be reclaimed: Windows temp, Recycle Bin size, browser
and app caches, and caches of developer/AI tools such as Claude (Code and
desktop), Codex CLI, VS Code, Cursor, Windsurf and package managers. The user
reviews each category and chooses what to clean.

**Rule catalog, not hard-coded paths:** `assets/cleanup/rules.json` (versioned,
schema-validated) lists each target with: id, app, path template
(`%LOCALAPPDATA%`, `%APPDATA%`, `%USERPROFILE%`, `%TEMP%`), glob, minimum age,
owning process names, provenance note and a safety tier:

| Tier | Meaning | Default selection |
|---|---|---|
| `cache` | Regenerated automatically (GPU/code cache, HTTP cache, temp) | selected |
| `regenerable` | Re-downloaded on demand (package caches, old extension versions, VSIX downloads) | selected, warns about bandwidth |
| `history` | User data that looks like clutter (AI chat/session transcripts, logs, workspace state) | **not** selected; user picks items via filters |
| `report_only` | Large but unsafe to remove here (Ollama/Hugging Face models, WinSxS, Windows Update store) | never actionable; shown with guidance |

Initial candidates (each path must be verified on this machine and covered by a
synthetic fixture before it ships): Windows `%TEMP%`; Recycle Bin size via
`SHQueryRecycleBin` (emptying uses the shell API with confirmation); Chromium
browser `Cache`/`Code Cache`/`GPUCache`; VS Code and Cursor `%APPDATA%\<app>\`
`Cache`, `CachedData`, `Code Cache`, `GPUCache`, `CachedExtensionVSIXs`, `logs`
and superseded extension versions; Claude desktop `%APPDATA%\Claude` caches;
Claude Code `~/.claude` debug logs/shell snapshots (cache) and session
transcripts (history); Codex `~/.codex` logs (cache) and sessions (history);
npm, Yarn, pnpm, pip, uv, NuGet, Gradle and Cargo download caches. Users can add
custom folders as `history` tier rules for tools not in the catalog.

**AI chat/session history view:** lists each session file (Claude Code project
transcripts, Codex sessions, and other catalog `history` entries) as its own row:
tool, project/workspace folder it belongs to, first/last activity, size, and
message count when the format is known. Filters: tool, project, older than N
days / date range, larger than N MB, and text search over file names and project
paths only (transcript contents are not indexed or displayed). The user ticks
which sessions to keep or remove; "select all matching filter" is a convenience
that still opens the full confirmation popup. Nothing in this view is
pre-selected.

**Old logs view (added 2026-11-09):** a Logs tab lists log and diagnostic files
in three groups, each row showing path, owner, size, last modified and age:

- **Windows:** `%WINDIR%\Logs` (CBS, DISM and others), `%WINDIR%\Panther`,
  `%WINDIR%\Temp`, Windows Error Reporting archives and queues
  (`%ProgramData%\Microsoft\Windows\WER`), crash dumps (`%LOCALAPPDATA%\CrashDumps`,
  `%WINDIR%\Minidump`, `%WINDIR%\MEMORY.DMP`). Event logs (`.evtx`) are shown as
  report-only with their size; clearing them is not offered in this phase.
- **Apps:** catalog `logs` entries (VS Code, Cursor, Claude, Codex, browsers and
  others) plus a generic search for `*.log`, `*.log.N`, `*.etl` and `*.dmp`
  under `%APPDATA%`, `%LOCALAPPDATA%` and `%ProgramData%`.
- **ZeroDay Scanner:** this app's own logs, with the retention setting shown
  next to them. The log file currently being written is never removable.

A file counts as **old** when its last-modified time is older than a chosen
age (default 30 days; options 7/30/90/180 days or custom). Filters: group, app,
age, minimum size. Nothing is pre-selected; "select all old logs in this group"
still opens the shared confirmation popup. Files in use (for example the
current `CBS.log`) are skipped and reported. Windows log folders need
administrator mode; in limited mode they are listed as "needs administrator".

**Safety rules:** scanning only measures sizes (no content reads beyond
metadata). Skip a category while its owning process runs (for example
`Code.exe`, `Cursor.exe`, `claude.exe`) and say so. Never follow junctions or
leave the resolved root; never touch credentials, settings, `settings.json`,
keybindings, MCP config, auth tokens or extension state. Removal uses the
shared confirmation popup from §8 (Recycle Bin by default, permanent delete via
checkbox). Files in use are skipped and reported, not forced. No
scheduled/automatic cleaning.

**Status 2026-12-11 (owner request):** caches of running apps are selectable; removal
skips each file the app holds open and reports it as in use. Temp has no minimum age.
A Docker section (`src/core/docker_cleanup`, `src/platform/docker_cli`,
`src/app/docker_controller`, `qml/components/DockerPanel.qml`) lists containers,
images, volumes and unused build cache through the Docker Desktop CLI and removes
confirmed items with validated, non-forced commands. Implemented and fixture-tested
with a fake CLI; not yet run against a live Docker engine (it was stopped on the
development PC).

**UI (`qml/pages/CleanupPage.qml`):** categories grouped by app with size, item
count, tier badge (text + colour), last-modified range, "why this is safe"
text from the catalog, and an expandable path list. The total shown is "selected
for cleanup", separate from "report only".

### 10. Malicious / obfuscated package scanner (planned 2026-11-09)

Statically inspect installed packages for supply-chain malware: npm packages in
`node_modules` (and global npm/pnpm/yarn stores), Python packages in
`site-packages`/virtualenvs, and VS Code/Cursor extensions. **Read-only, static
only: never execute, `require`, `import`, install or run package scripts, and
never contact a registry.**

Signals, each with a rule id, version, matched file/offset and excerpt:

| Signal | Example | Weight |
|---|---|---|
| Known-malicious IOC | name+version in an offline, pinned malicious-package list (e.g. OpenSSF malicious-packages / OSV export, license and provenance recorded) | `known_malicious` |
| Install-time execution | `preinstall`/`install`/`postinstall` running `node -e`, `curl`/`wget`/`iwr`, `powershell -enc`, `bash -c`; Python `setup.py`/`.pth` executing code | strong |
| Decode-then-execute | `eval`/`Function`/`exec`/`vm.runIn*` fed by `Buffer.from(..., 'base64')`, `atob`, hex, `String.fromCharCode` chains, `zlib`/`marshal` | strong |
| Obfuscation | `_0x` identifier tables, very long encoded string literals, high-entropy blobs, string-array rotation | weak alone |
| Sensitive access + egress | reads `.npmrc`, `.ssh`, browser profiles, wallet files, env tokens **and** contains network/exfil APIs or webhook/paste/IP URLs | strong combined |
| Typosquat | name within a small edit distance of a popular package list and not that package | weak alone |
| Native/binary drop | unexpected `.exe`/`.dll`/`.node` downloaded or written by install scripts | medium |

Classification rules (AGENTS.md "show rule and evidence"):

- Minified or obfuscated code alone is **not** malicious; many legitimate
  packages ship minified bundles. Weak signals alone produce at most
  `needs_review` with low severity; combinations of strong signals produce
  `needs_review` high; only an IOC match produces `known_malicious`.
- Encoded payloads may be decoded **in memory, bounded (size/depth limits),
  for display only**; decoded text is never written to disk or executed.
- Patterns run through the existing YARA-X engine as a separately licensed,
  versioned rule pack, plus C++ checks for `package.json`/`setup.py` scripts.
- Bounded reads: skip files larger than a limit, cap per-package work, record
  skipped/oversized/unreadable files as coverage gaps.
- Results show package name, version, path, owning project, which signals fired
  and why. Response: per-file quarantine, or removal of the whole package folder
  through the §8 popup, plus guidance to run `npm uninstall`/`pip uninstall`
  and rotate any credentials the package could read. The app does not run
  package managers.

Tests: synthetic, inert fixtures only (fake packages whose "payload" decodes to
a harmless marker string), benign minified bundles that must stay below
`needs_review` high, and an IOC list fixture. Never ship or download real malware.

### 11. `node_modules` and dependency-folder cleaner (planned 2026-11-09)

Find `node_modules` folders on a chosen drive or folder and let the user delete
them; they are recreated by `npm install` / `npm ci` / `yarn` / `pnpm install`.

- Report only **top-level** `node_modules` (not ones nested inside another
  `node_modules`). Each row: project folder, size, file count, lockfile present
  (`package-lock.json`, `yarn.lock`, `pnpm-lock.yaml`, `bun.lockb`), last
  modified time of the project, and package manager guess.
- Warn when there is no lockfile (a reinstall may resolve different versions)
  and when `package.json` is missing (may not be regenerable). Skip folders
  outside a recognizable project unless the user ticks them explicitly.
- Filters: drive/folder, "not touched in N days", minimum size. Sort by size.
- Optional extra regenerable folders, off by default: `.next`, `.nuxt`,
  `.turbo`, `.parcel-cache`, `__pycache__`, `.pytest_cache`, `.mypy_cache`.
- Size measurement does not follow junctions/symlinks (pnpm/yarn workspaces use
  them), so shared stores are not double counted or deleted.
- Deletion uses the §8 popup. Recycle Bin is the default, but the popup warns
  that very large trees can be slow or exceed the Recycle Bin quota and suggests
  permanent delete for `node_modules`. Deletion removes links without following
  them, uses `\\?\` long paths, clears read-only attributes inside the confirmed
  root only, skips locked files (for example a running dev server) and reports
  partial results truthfully.

### 12. Scan center, scan types and profiles (planned 2026-11-09)

**Nothing scans until the user presses Start.** This is already true today: launch
only enumerates drive letters every 15 s (metadata, no file reads). Keep that, move
it to device-change notifications, and add a test that launch performs no scan,
hash, collector or network snapshot.

New **Scan center** page: one card per scan type with a plain description, what
it reads, typical duration, whether it needs admin, and a Start button. Cards can
be ticked and run together with "Start selected".

| Scan type | What it runs |
|---|---|
| Quick scan | Existing browser, registry, hosts, DNS-cache and known-path checks |
| File system scan | Inventory + SHA-256 + indicator matching on chosen folders/drives |
| Deep scan | Quick + file system on all fixed drives + YARA-X patterns + package scan + registry target hashes (not the upstream `--deep` sweep) |
| Network scan | Socket/listener snapshot, process correlation, IOC matching |
| Package scan | §10 |
| Duplicate scan | §8 |
| Storage cleanup scan | §9, including AI history |
| `node_modules` scan | §11 |
| Custom | User picks checks, targets and limits; saved as a named profile |

- Profiles (`scan_profiles`, validated JSON) can be saved, renamed, duplicated
  and used by schedules. Built-in presets cannot be edited, only copied.
- A **job runner** (`src/app/job_runner.*`) queues every run, whether manual,
  scheduled or background: one disk-heavy job at a time, light jobs alongside,
  pause/cancel per job, state persisted so a restart shows what was interrupted.
- A **Running jobs** panel (header chip + drawer) shows progress for all jobs.
- Results use plain, truthful language: "3 items need your review", or "No
  known indicators found in the areas checked; 12 areas could not be checked".
  Never "your PC is safe".

### 13. Schedules, background mode and notifications (planned 2026-11-09)

**Schedules** (Schedules page): attach a profile to once / daily / weekly (pick
days) / monthly / at login after a delay. Options: only when idle, only on AC
power, skip during full-screen apps, maximum run time, and a missed-run rule
(run at next start, or skip). Next run time is shown on the Dashboard.

- Schedules run **read-only scans only**. They never quarantine or delete; a
  scheduled cleanup scan ends with "12.4 GB can be freed: review".
- Phase 1: an in-app scheduler while the app runs (window or tray).
- Phase 2 (optional): a per-user Windows Task Scheduler task that starts
  `zeroday_scanner.exe --run-profile <id> --background`, so schedules run when
  the app is closed. No admin. Created and removed only from Settings, listed
  there, and removed by the uninstaller.

**Background mode:** a "close to tray" option (asked on first close, off by
default) and a "start with Windows, minimized" option (HKCU Run entry, off by
default). Tray icon shows idle / scanning % / needs review, with a menu: Open,
Start quick scan, Pause all jobs, Quit. Background jobs use low I/O and CPU
priority and pause on battery saver.

**Notifications:**

- Events: scan finished (one summary), new finding needing review (grouped by
  severity), known-malicious indicator match (high), schedule missed or failed,
  coverage problems, space available to free, batch action finished or failed,
  repair tool finished.
- In-app **notification center** (bell in header) backed by a `notifications`
  table: read/unread, time, and a link to the finding, job or page.
- Windows toasts through the tray icon. One toast per scan, not one per file,
  with rate limiting. Toasts show counts, not paths, because they can appear on
  the lock screen. Clickable toasts with actions need the installer's Start-menu
  shortcut and AppUserModelID; check the Qt 6.8 API with Context7 before building.
- Settings: on/off per event type, minimum severity, quiet hours, do not
  disturb during full-screen apps.

**What "live threat updates" means here:** findings appear as soon as a running
scan produces them, and scheduled/background scans notify when done. This is not
antivirus real-time (on-access) protection, which needs a kernel filter driver
and is out of scope. An optional later step watches user-chosen folders such as
Downloads (`ReadDirectoryChangesW`, bounded queue) and scans new files; it is
labelled "watched folders", not "real-time protection".

### 14. Windows system health and repair tools (planned 2026-11-09)

A **System health** page runs Windows' own repair tools. Checks and repairs are
on separate tabs so read-only checks are the obvious first step.

| Tab | Tool | Command (allow-listed) | Changes the system? |
|---|---|---|---|
| Check | Component store quick check | `DISM /Online /Cleanup-Image /CheckHealth` | No |
| Check | Component store full scan | `DISM /Online /Cleanup-Image /ScanHealth` | No |
| Check | System file check | `sfc /verifyonly` | No |
| Check | Disk check (read-only) | `chkdsk X:` with no repair switches | No |
| Repair | Repair component store | `DISM /Online /Cleanup-Image /RestoreHealth` | Yes |
| Repair | Repair system files | `sfc /scannow` | Yes |
| Repair | Fix disk errors | `chkdsk X: /f` | Yes |
| Repair | Fix errors + scan bad sectors | `chkdsk X: /r` | Yes (can take hours) |

- **Guided "Repair Windows" wizard:** CheckHealth, then ScanHealth, then
  RestoreHealth only if corruption was reported, then `sfc /scannow`, then a
  summary and a restart suggestion. Each repair step asks for confirmation.
- **Elevation (owner decision 2026-11-09, see §17):** the app itself runs as
  administrator after the user accepts the UAC prompt at launch. Clicking a
  check or repair runs the tool directly from the app with `QProcess` (no extra
  prompt) and streams stdout/stderr live into the log view. Commands still come
  only from a fixed allow-list (command id + validated local drive letter), with
  no free-text arguments and no shell, run by absolute System32 path, and every
  run's output is also saved to an app-owned log file. If the app was started
  without admin (UAC declined), the page offers "Restart as administrator".
- **Live output:** progress percentages are parsed where the tool prints them
  (DISM, sfc); otherwise the progress bar is indeterminate. The raw log is
  always available. The result comes from exit codes and known messages; the
  app never claims "fixed" unless the tool said so. Paths to `CBS.log` and
  `DISM.log` are shown.
- **Disclosures and warnings:** RestoreHealth may download files from Windows
  Update (Microsoft's servers, not ours); an advanced option uses a
  user-selected install image with `/Source` and `/LimitAccess`. `chkdsk /f` or
  `/r` on the system drive or an in-use volume is scheduled for the next
  restart: the app says so, asks to confirm, and shows how to cancel
  (`chkntfs /x X:`). Keep laptops on AC power and do not power off during repair.
- Read-only checks can be cancelled. Repairs show "cannot be safely
  cancelled" instead of a cancel button. Only one maintenance tool runs at a
  time; an existing DISM/sfc run is detected and reported.
- Each run is stored in `maintenance_runs` (tool, drive, start/end, exit code,
  result, log path) and appears in history and notifications.
- Tests: allow-list and argument validation (rejects unknown ids, `..`,
  UNC paths, extra arguments), exit-code and output parsing on recorded sample
  output, no command runs without a click. Real repair runs are a manual acceptance
  step on a disposable VM, not CI.

### 15. Navigation, dashboard and UX (planned 2026-11-09)

Sidebar groups (collapsible; compact dropdown below 1050 px as today):

- **Dashboard**
- **Scan:** Scan center, Schedules
- **Results:** Findings, Files, Network, Packages
- **Clean up:** Storage usage, Duplicates, Storage & caches, AI history, Logs,
  `node_modules`, App leftovers
- **System health:** Check, Repair
- **Records:** Quarantine, Scan history, Action log
- **Settings:** General, Scans, Notifications, Background & startup,
  Privacy & retention, Appearance

Header: running-jobs chip, notification bell, command palette (existing).

**Dashboard:**

- A status card with a truthful summary: last scan time, what it covered,
  items needing review, and areas it could not check.
- A large **Start scan** button with a menu of scan types and saved profiles.
- Tiles: findings to review, space you can free (with "as of" time),
  duplicate waste, system health last result, network snapshot age, next
  scheduled scan. Every tile has an empty state until real data exists and
  links to its page.
- A recent activity feed (scans, actions, repairs), linking to details.

**UX rules:** plain language with a short explanation for terms (indicator,
SHA-256, quarantine); one primary action per page; advanced options collapsed
by default; the same confirmation popup everywhere; Recycle Bin as the default
undo; in-app toasts for finished actions; an optional, skippable three-step
first-run tour; keyboard shortcuts; and the existing accessibility, contrast,
reduced-motion and resize tests extended to every new page.


### 16. Leftovers of uninstalled apps (planned 2026-11-09)

Find folders, registry keys and entries that uninstalled apps left behind, show
why each one looks orphaned, and let the user keep or remove each item.

**Inventory of what is installed (read-only):** Uninstall keys in HKLM 64-bit,
HKLM 32-bit (`WOW6432Node`) and HKCU; MSI products; Store/AppX packages; running
processes; services; scheduled tasks; Run/RunOnce entries.

**Leftover candidates:**

| Kind | Where | Example |
|---|---|---|
| App folders | Program Files, Program Files (x86), ProgramData, `%APPDATA%`, `%LOCALAPPDATA%`, `LocalLow` | `C:\Program Files\OldApp` with no installed app owning it |
| Orphan uninstall entries | Uninstall keys | Entry whose `InstallLocation` and `UninstallString` target are missing |
| Vendor/app registry keys | `HKCU\Software\<Vendor>`, `HKLM\SOFTWARE\<Vendor>` (both views) | Key for an app no longer installed |
| Broken startup entries | Run/RunOnce | Points to a missing executable |
| Broken shortcuts | Start menu, Desktop | `.lnk` target missing |
| Services, scheduled tasks, shell extensions, file associations pointing to missing files | — | Report only in the first version |

**Confidence, shown with the reason for each item:**

- **High:** the thing it points to is missing (orphan uninstall entry, broken
  Run entry or shortcut), or the folder/key name matches an app the user
  uninstalled earlier while this app was recording the installed list.
- **Medium:** folder or key name matches an uninstall entry's publisher/name
  that is no longer installed, and nothing installed, running or scheduled
  references it.
- **Low:** no installed app matches the name, but there is no positive sign it
  was left behind. Never pre-selected.

**Never offered for removal:** Windows, Microsoft/system components, drivers,
`Common Files`, shared runtimes (VC++, .NET, Java), anything referenced by an
installed app, service, task or running process, and anything under protected
locations. A folder holding an executable that is currently running is skipped.

**Removal:**

- Folders, files and shortcuts use the shared popup (Recycle Bin by default,
  permanent delete via checkbox).
- Registry items have no Recycle Bin, so each key is **exported to a backup
  first** (in the app vault, journaled), then removed with `RegDeleteTreeW` in
  the exact registry view. The Action log offers **Restore** for every removed
  key. Removal is refused if the backup could not be written and verified.
- Items are revalidated just before acting (still orphaned, same path/key,
  nothing started referencing it).

Tests: synthetic registry keys under a disposable test hive or a dedicated
`HKCU\Software\ZeroDayScannerTests` root, synthetic folders, backup/restore
round-trip, refusal when the backup fails, protected-list refusal, 32/64-bit view
handling. Never touch real installed apps in tests.

### 17. Administrator mode (owner decision 2026-11-09)

The app asks for administrator rights at launch so repairs, whole-drive fast
scans and HKLM leftovers work without extra prompts.

- The executable stays `asInvoker`; on launch it relaunches itself with
  `ShellExecuteEx` `runas`, which shows the normal UAC prompt. Accepted: the
  elevated instance runs with full features. Declined: the app keeps running in
  **limited mode** with admin-only features disabled and clearly labelled, plus
  a "Restart as administrator" button. A Settings option turns the launch
  prompt off. Never elevate silently.
- An always-elevated app must not live in a user-writable folder, or other
  programs could replace its files and gain admin rights. So the installer
  moves to a **per-machine Program Files install** (installer itself needs
  admin), and portable ZIP builds warn when run elevated from a writable folder.
- Harden DLL loading (`SetDefaultDllDirectories`, no current-directory search),
  load Qt plugins only from the install folder, and keep user data under the
  user's profile, not next to the executable.
- Windows blocks drag-and-drop from normal Explorer into an elevated window, so
  folder selection uses the file picker and drive list (already the case).
- Admin rights do not change file-action rules: protected locations,
  revalidation and the confirmation popup still apply. Scans stay read-only.
- "Start with Windows" for an elevated app needs a Task Scheduler task with
  highest privileges instead of a Run entry. It is off by default, created only
  from Settings after a confirmation, and removed by the uninstaller.

### 18. Fast parallel scan engine (planned 2026-11-09)

One shared engine for file system scans, deep scan, duplicates, storage cleanup,
`node_modules` and package scans.

**Pipeline with bounded queues (backpressure between every stage):**
enumerate → filter/exclude → group (size or rule) → read/hash → evaluate → batched
SQLite writer → batched UI model update.

**Fast enumeration:**

- With admin on NTFS: read the Master File Table through the USN change journal
  (`FSCTL_ENUM_USN_DATA`) to list every file on a volume in seconds, then read
  sizes/times by file ID only for the files that need them.
- Otherwise: `FindFirstFileExW` with `FindExInfoBasic` and
  `FIND_FIRST_EX_LARGE_FETCH`, or `GetFileInformationByHandleEx` directory
  queries that return file IDs, sizes and times without opening each file.
- Parallel directory walking with a work-stealing queue; one task per directory.
- Repeat scans: the USN journal tells which files changed since the last scan,
  so unchanged files are skipped (fall back to a full walk if the journal was
  reset).

**Fast reading and hashing:**

- Detect SSD vs HDD per physical disk (`IOCTL_STORAGE_QUERY_PROPERTY`, seek
  penalty). SSD/NVMe: several concurrent readers; HDD: one or two sequential
  readers to avoid seek thrash. Different physical disks run in parallel.
- Large aligned reads (around 1 MiB, tuned by benchmark) with
  `FILE_FLAG_SEQUENTIAL_SCAN`, double-buffered so reading and hashing overlap.
- SHA-256 through Windows CNG (BCrypt), which uses CPU SHA extensions where
  available. No hand-written crypto.
- Hash cache keyed by volume serial + file ID + size + last-write time (+ USN
  where available): unchanged files are never re-hashed.
- Duplicates: size grouping and partial reads remove most files before any
  full hash.

**Threads, async and UI:**

- Separate pools for enumeration (I/O-bound), hashing/rules (CPU-bound, sized to
  cores) and one SQLite writer thread per database (WAL mode, prepared
  statements, large transactions).
- Workers use `std::jthread`/`std::stop_token` or `QThreadPool` with
  cancellation checked between chunks; results reach QML through queued
  signals batched about every 100 ms. No per-file signals, no work on the UI
  thread.
- Memory stays bounded for millions of files: paths are stored as parent-folder
  id + name, large result sets are paged from SQLite, not kept in QML.
- Background and scheduled jobs run at low CPU and I/O priority; foreground
  scans run at normal priority with a "max speed" option.

**Robustness:** every stage reports failures as coverage gaps instead of
crashing; worker exceptions are caught, logged and reported per job; a crashed
job leaves a resumable state; risky parsing (package scanner decoding) has strict
size/time limits.

**Benchmarks:** synthetic trees (1 M empty files, 100 k small files, 1 k large
files, deep nesting, long paths) on SSD and HDD where available. Record baseline
numbers in docs/VERIFICATION.md first, then set regression thresholds from
measured results, not invented targets.


### 19. Storage usage analyzer (separate tab, planned 2026-11-09)

A **Storage usage** page shows what is taking space on a chosen drive or folder,
so the user can find large files quickly. It uses the §18 engine (MFT
enumeration in administrator mode, so a whole drive lists in seconds) and only
reads metadata, never file contents.

Views (tabs inside the page):

- **Largest files:** top N files (default 500) by size with path, type, size,
  modified time, and a share-of-drive bar. Filters: drive/folder, type, size
  range, older than N days.
- **Largest folders:** folder tree sorted by total size, expandable, with file
  count, so big folders are easy to drill into. A treemap view is optional and
  uses the same data.
- **By type:** totals and counts per category: Videos, Images, Audio,
  Archives, Installers (`.exe`/`.msi` in Downloads), Disk images (`.iso`,
  `.vhd(x)`, `.vmdk`), Documents, Code projects, Executables/libraries, System,
  Other. Clicking a category lists its files. Categories come from extensions and
  are labelled as such.
- **By size range:** buckets Tiny (< 1 KiB), Small (1 KiB–1 MiB), Medium
  (1–100 MiB), Large (100 MiB–1 GiB), Huge (> 1 GiB), with count and total size,
  plus a "folders with the most small files" list.

Accuracy rules: show both logical size and size on disk (compressed and sparse
files differ); count hard-linked files once; show cloud placeholders (OneDrive)
with their on-disk size and do not download them; list unreadable folders as
"not counted" with the total marked incomplete; show the scan time ("as of").

Actions per row: open in Explorer, copy path, and select for removal through the
shared confirmation popup (Recycle Bin by default, permanent delete via
checkbox). Nothing is pre-selected; protected system locations are not
selectable. Results are paged from SQLite and the views are virtualized, so
millions of files stay responsive.

Tests: synthetic trees with known sizes per type and bucket, hard links,
sparse/compressed files, unreadable folders, and counts that must match the
file system scan for the same tree.


### 20. Adaptive resource governor and performance rules (planned 2026-11-09)

The app detects the machine it runs on and sizes its work to it, so parallel
scans stay fast without freezing the app or the PC.

**What it measures** (at launch, then every few seconds while jobs run):

- CPU: physical/logical cores and hybrid P-core/E-core layout
  (`GetLogicalProcessorInformationEx`), overall CPU load (`GetSystemTimes`).
- Memory: total and free RAM (`GlobalMemoryStatusEx`) and Windows low-memory
  notifications (`CreateMemoryResourceNotification`).
- Disks: SSD/NVMe vs HDD per physical disk, and which volumes share a disk.
- Power: AC vs battery and battery saver (`GetSystemPowerStatus`).
- GPU: adapters, dedicated vs integrated, and video memory (DXGI).
- User activity: foreground full-screen app, and the app's own UI
  responsiveness (an event-loop heartbeat).

**What it controls:**

- Thread counts: CPU-bound work (hashing, rules, pattern matching) uses up to
  physical cores minus one, always leaving room for the UI thread. I/O readers
  follow disk type (§18). Background jobs get fewer threads.
- Memory budget: queue lengths, read buffers and batch sizes scale with free
  RAM, inside a fixed minimum and maximum. Under memory pressure the engine
  shrinks queues and pauses enumeration instead of growing.
- Self-tuning: readers are added while throughput rises and removed when
  throughput stops improving or latency rises, so the app finds the best level
  for each disk instead of using fixed numbers.
- Priority: foreground scans run at normal priority; background and scheduled
  work uses low CPU and I/O priority and Windows EcoQoS (efficiency cores on
  hybrid CPUs). Work slows down on battery, during full-screen apps and when
  other programs are using the CPU heavily.
- Limits are named constants with a documented reason, shown in Settings →
  Performance with an "Automatic" default and manual overrides
  (max threads, memory budget, "max speed" for foreground scans).

**GPU use, stated honestly:**

- The interface already draws on the GPU (Qt Quick renders through
  Direct3D). The governor keeps that, and falls back to the software renderer
  when the GPU driver fails (the existing `--software-renderer` option becomes
  automatic).
- Scanning work stays on the CPU: hashing, file listing, registry reads and
  pattern rules are limited by disk speed and branching, and SHA-256 already
  uses the CPU's hardware SHA instructions. Copying data to the GPU would cost
  more than it saves. GPU compute is only considered if a benchmark shows a clear
  win for a specific task; none is planned.

**Keeping the app from hanging (frontend and backend):**

- The UI thread never reads files, hashes, queries big tables, or waits on a
  lock held by a worker. Workers talk to the UI only through queued signals.
- Model updates are batched (about every 100–250 ms) and incremental: insert or
  change only the affected rows; never reset a whole list during a scan.
- Sorting, filtering and search for large lists run in SQLite or a worker and
  return one page at a time.
- The heartbeat watchdog logs any UI stall and automatically lowers the update
  rate if the UI falls behind.
- QML: compile QML ahead of time (`qmlcachegen`/`qmlsc`), load pages with
  asynchronous `Loader`s, use `ListView`/`TableView` with delegate reuse, load
  images asynchronously, keep JavaScript in bindings small, avoid expensive
  layer/shader effects in lists, and respect reduced motion.
- Backend: bounded work-stealing queues, minimal lock contention, one SQLite
  writer per database in WAL mode, prepared statements and large transactions,
  cancellation checked between chunks.
- Measure before tuning: QML Profiler and Windows Performance Recorder traces
  for the UI; per-stage throughput counters for the engine; record results in
  docs/VERIFICATION.md.

### 21. UI polish (last milestone, planned 2026-11-09)

Done after the feature milestones, on the current Qt Quick framework. Issues
below come from the 2026-11-09 screenshot of the Overview page at 1920×1080.

- **Window title bar:** replace the white Windows title bar with a custom,
  theme-coloured title bar in a Linux (GNOME/Adwaita-style) look: round
  minimize, maximize/restore and close buttons on the right, app name and
  breadcrumb in the same row, and the search trigger and theme toggle merged
  into it. This removes a whole row of wasted height. It must keep native
  behaviour: drag to move, double-click to maximize, resize edges, window
  shadow, Aero Snap and the Windows 11 Snap Layouts flyout on the maximize
  button, keyboard access and screen-reader names for the buttons. Implement
  with native hit-testing (`WM_NCCALCSIZE`/`WM_NCHITTEST`) or a vetted library
  such as QWindowKit; check current Qt 6.8 docs with Context7 first. Fallback
  when that fails: keep the native frame but colour it with DWM dark mode.
- **Command palette:** Ctrl+K already opens it. Make the header trigger look
  like a search box with a "Ctrl K" key hint. The palette gets fuzzy search
  grouped into Pages, Actions, Scans, Settings and Recent, arrow-key navigation,
  Enter to run, Esc to close, and Ctrl+K working even when a text field has focus.
- **Spacing and sizes:** the screenshot shows too much empty space: tall
  sidebar rows, a tall empty band above the cards, oversized stat cards and
  wide gaps. Audit every page against the Theme tokens: sidebar rows about
  36–40 px, header about 48–56 px, card padding 16–20 px, section gaps 16–24 px.
  Add a Comfortable/Compact density setting, and check at 100%, 125% and 150%
  display scaling.
- **Typography:** consistent type scale, tabular figures for numbers, app name
  on one line in the sidebar, and no text that wraps oddly at common widths.
- **Header clean-up:** remove the person icon, since there are no accounts
  (move its "local workspace" info to Settings → About).
- **Paths:** show Windows paths with backslashes (`C:\`, not `C:/`).
- **Scan setup:** the drive dropdown, Refresh, "Scan entire drive", "Choose
  folder", the clear (×) button and "Start inventory" become one target picker
  plus one Start button (replaced by the Scan center from M8).
- **Progress:** an indeterminate bar that is clearly animated and labelled
  ("Counting files…"), live counts alongside, and percentages only once the
  total is known.
- **Components:** one set of buttons, inputs, menus, dialogs, toasts, empty
  states and skeletons with consistent sizes, hover/pressed/focus states and
  icon alignment.
- **Findings list lag:** `ReviewRows::rebuild` (`src/app/ui_state.cpp`) copies
  and resets the whole findings list up to 20 times a second during a scan,
  on the UI thread. Replace it with incremental inserts and paged sorting and
  filtering. This is a small, isolated fix and can be pulled forward at any time.
- **Acceptance:** before/after screenshots at all eight sizes and three
  scaling levels, the existing layout, contrast and keyboard tests extended,
  title bar behaviour checked by hand on Windows 10 and 11, and no UI stall
  over the heartbeat threshold during a whole-drive scan.

### 22. HTML scan reports (planned 2026-11-09)

Every scan (and every combined Scan center run) can be saved as a
**single, self-contained, pre-formatted HTML report** that opens in any browser
and prints cleanly. The existing JSON export stays for machine use.

**Report contents, in order:**

1. **Header:** app version, report time, scan id, profile/scan types, start,
   end and duration, administrator or limited mode, indicator feed version and
   date, rule pack versions.
2. **This system:** Windows edition, version and build, architecture, computer
   name and user name (both can be hidden with a "redact" option), CPU model and
   cores, total RAM, each local drive (letter, file system, size, free space,
   SSD/HDD), and graphics adapter. Read locally; nothing is sent anywhere.
3. **Summary:** plain-language result, counts (discovered, completed, hashed,
   skipped, failed, findings by severity), and what could not be checked.
4. **Findings:** each with the **complete path**, SHA-256, size, evidence grade,
   verdict, rule id and version, matched indicator and its provenance, first/last
   seen history, and the user's decision (ignored, quarantined, removed).
5. **Coverage:** every check with completed/partial/skipped/unsupported/failed
   and the reason.
6. **Details by scan type** when they ran: per-extension totals, network
   observations, duplicates, cleanup and storage-usage summaries, package
   signals, leftovers, system health results.
7. **Actions taken** in this run (journal entries with outcome).

**Format and safety rules:**

- One `.html` file with inline CSS, the logo embedded as a data URI, no
  external fonts, scripts, images or links, and a strict Content Security Policy
  (`default-src 'none'; style-src 'unsafe-inline'; img-src data:`). Collapsible
  sections use `<details>`, so no JavaScript is needed.
- Every value is HTML-escaped: file names and registry values can contain
  `<script>` or other markup and must display as text.
- Light and dark styles (`prefers-color-scheme`), print stylesheet with page
  breaks, severity shown as text and colour, monospace full paths that wrap.
- The full file inventory can be huge; the report includes all findings and
  summaries, and the complete inventory only when the user ticks it (with a size
  warning); CSV export is offered for very large inventories.
- Generated in a C++ worker from fixed templates, never in QML. The save dialog
  warns that the report contains full paths and system details.
- Tests: golden-file snapshot of a synthetic report, hostile file names
  (`<script>`, quotes, Unicode, very long paths) rendered as text, no `http`
  or external references in output, redact option removes computer and user
  names everywhere, and generation of a large synthetic report within bounded
  memory.

### 23. Installer upgrades (planned 2026-11-09)

The Inno Setup installer already uses a fixed `AppId` and closes the running app
(`CloseApplications=yes`), so installing over the same install type replaces
files in place. To make upgrades reliable and visible:

- **Detect an existing install** in both per-user (HKCU) and per-machine (HKLM)
  uninstall keys for this `AppId`, read its version and folder, and show
  "Upgrade 0.1.0 → 0.2.0", "Repair 0.2.0" (same version) or "Newer version
  installed" (downgrade: warn and require explicit confirmation).
- **Move from per-user to per-machine** (needed for administrator mode, §17):
  when an older per-user install exists, uninstall it silently after the user
  confirms, keep the workspace, then install per-machine.
- **Close the app cleanly:** the app handles Restart Manager/end-session
  messages, pauses or cancels running jobs, finishes journal writes, closes the
  tray icon and exits; the installer waits and reports if it cannot.
- **Remove stale files** from the previous version (old Qt plugins, renamed
  DLLs) with `[InstallDelete]`, so old and new files never mix.
- **Keep user data:** the workspace (database, logs, quarantine vault, reports,
  settings) is never touched by upgrade or uninstall. On first launch after an
  upgrade, the app backs up the database before running schema migrations and
  reports the result.
- Re-register or update what the app created (Start-menu shortcut and
  AppUserModelID, scheduled task, start-with-Windows entry) to point at the new
  version.
- Support silent upgrades (`/SILENT`, `/VERYSILENT`) for future use. An in-app
  "check for updates" would contact a server, so it is not planned by default;
  if added later it is opt-in and off by default.
- Tests on a clean VM: fresh install, upgrade with the app running and a scan
  in progress, same-version repair, downgrade prompt, per-user → per-machine
  move, uninstall keeps the workspace, database migrated with a backup.

### Development workflow and Git (applies to every milestone)

- One branch per milestone or feature from `main`, named like
  `feat/m7-scan-center` or `fix/findings-list-lag`.
- Small Conventional Commits (`feat:`, `fix:`, `refactor:`, `test:`, `docs:`,
  `security:`, `build:`), one logical change each, every commit building.
- Before each commit: `./scripts/build.ps1 -Preset core-debug`, the Qt
  desktop build with CTest, and `python tests/test_schema.py` pass.
- In the same branch, update PLAN.md status, README.md, docs/VERIFICATION.md and
  a root `CHANGELOG.md` (Keep a Changelog format; CHANGELOG-UI.md is merged into
  it).
- Open a pull request; the Windows CI workflow must pass before merging to
  `main`. Releases are tagged `vX.Y.Z` with the version bumped in CMake and the
  installer together.
- Never commit build outputs, `dist/`, local databases, reports, logs or secrets.

### 24. False-positive fix and "Mark as safe" (planned 2026-11-09, do first)

**Observed false positive (2026-11-09 screenshot):**
`C:\Windows\WinSxS\wow64_microsoft-windows-data-pdf_…\Windows.Data.Pdf.dll` was
flagged as `double-extension-executable-or-script` (medium). The rule in
`findingRuleFor` (`src/app/scan_controller.cpp`) only checks whether the name
contains `.pdf.`, `.doc.`, `.xls.`, `.jpg.` or `.png.` and ends in an executable
or script type. Windows uses dotted namespace names (`Windows.Data.Pdf.dll`), so
many genuine Windows files match. The user checked these hashes on VirusTotal
and they are known Windows files.

**Rule fix:**

- Apply the double-extension rule only to types a user would double-click
  (`.exe`, `.scr`, `.com`, `.pif`, `.bat`, `.cmd`, `.js`, `.jse`, `.vbs`, `.vbe`,
  `.wsf`, `.hta`, `.ps1`, `.lnk`), not to `.dll` or `.sys`.
- Treat stronger lure signs separately and report them: spaces or padding before
  the real extension (`invoice.pdf      .exe`) and Unicode direction-override
  characters (U+202E) in the name.
- Check Windows signatures properly: most Windows component-store files are
  **catalog-signed**, which plain `WinVerifyTrust` on the file does not see. Add
  a catalog lookup (`CryptCATAdminAcquireContext2`,
  `CryptCATAdminCalcHashFromFileHandle2`, `CryptCATAdminEnumCatalogFromHash`,
  then `WinVerifyTrust` with `WTD_CHOICE_CATALOG`). Record the signer as evidence.
- For a file in a Windows system location (`WinSxS`, `System32`, `SysWOW64`,
  `servicing`) that is validly signed by Microsoft, name-based heuristic rules
  produce at most an informational note, not "needs review". A signature is
  recorded as evidence, not as proof the file is safe, and published indicator
  matches are never downgraded.
- Tests: synthetic names `Windows.Data.Pdf.dll` (no finding), `invoice.pdf.exe`
  (finding), padded and U+202E names (finding with the stronger reason), and a
  catalog-lookup unit test against a known signed system file read-only.

**"Mark as safe" (user trust by exact content):**

- New finding button **Mark as safe**, next to Ignore. It trusts the file's
  exact SHA-256: future scans still record the observation and the rule that
  fired, but show it under **Trusted by you** and do not count it in "needs
  review", on any path where the same bytes appear. If the file changes, its hash
  changes and trust no longer applies.
- The dialog shows the hash, the path, an optional note ("0/72 on VirusTotal,
  checked 2026-11-09") and the scope: this file's content for all heuristic
  rules (default) or only for this rule (the existing ignore).
- **Bulk trust:** "Mark selected as safe" for several findings at once, through
  a confirmation popup listing each path and hash.
- **Never hides a published indicator:** if a trusted hash later matches a
  spyware/IOC indicator, the finding shows as needs review with a "you marked
  this safe on DATE, but it now matches indicator X" warning.
- **Manage:** Settings → Trusted files lists hash, an example path, date and
  note, with Revoke (reversible) and export/import as JSON.
- Stored as a user disposition (`trusted_content`), separate from verdicts;
  evidence and history are never changed. Reports show "Trusted by you on DATE:
  note".
- **Optional "Look up on VirusTotal":** opens
  `virustotal.com/gui/file/<sha256>` in the user's browser on click. The app
  itself never contacts VirusTotal; the button says the hash will be sent to
  VirusTotal by the browser.
- Schema: migration adds a `content` scope (SHA-256 only, optional note) to
  `ignore_rules`, or a new `trusted_content` table, with migration tests from
  schema 2.
- Tests: trust applies across paths with the same hash, not to changed content;
  revoke restores needs review; IOC match overrides trust; bulk trust lists every
  item; export/import round-trip.

### Robustness requirements (all new features)

- All scans run on bounded worker threads with cancellation, pause, backpressure
  and batched model updates; the UI thread never touches the filesystem.
- Background I/O priority option so scans do not freeze the machine; cap open
  handles and memory; handle millions of files using streaming/paged models.
- Long paths (`\\?\`), Unicode, access-denied folders, files changing or
  disappearing mid-scan, removable drives being unplugged, and full disks are
  handled and recorded as coverage gaps, never crashes or "clean" results.
- Every action is journaled before and after each item; after a crash or power
  loss, restart shows what completed, what was skipped and what needs review.
- Structured local logging (DEBUG/INFO/WARNING/ERROR) with retention controls.
- Fault-injection tests at each journal boundary, as already done for
  quarantine, plus large synthetic trees for performance regression checks.

### Architecture for features 8 to 24

- `src/core/duplicates.*`: size/hash grouping, wasted-byte arithmetic, Smart
  select strategies and the keep-one invariant (no Qt, fully unit-tested).
- `src/core/cleanup_policy.*`: rule/tier types, catalog validation, path-template
  expansion contract, age filters.
- `src/core/package_signals.*`: signal types, scoring/combination rules and
  verdict mapping (pure, unit-tested).
- `src/platform/duplicate_scan.*`, `src/platform/cleanup_scan.*`,
  `src/platform/package_scan.*`, `src/platform/dependency_dirs.*`: bounded,
  cancellable workers with batched model updates and their own SQLite writer.
- `assets/packages/`: pinned offline malicious-package list and YARA-X rule
  pack, each with license and provenance.
- `src/response/recycle_service.*`: handle-revalidated Recycle Bin move through
  `IFileOperation`; reuses the quarantine vault for the alternative path.
- `src/app/duplicate_controller.*`, `src/app/cleanup_controller.*`: QML-facing
  paged models and commands.
- `src/storage/003_cleanup.sql`: `duplicate_runs`, `duplicate_groups`,
  `duplicate_members` (identity, size, times, hash state, selection, reason),
  `cleanup_runs`, `cleanup_items`, and a `cleanup_actions` journal. The current
  `action_journal` requires a finding id, so cleanup gets its own journal with
  actions `recycle`, `permanent_delete`, `quarantine`, `empty_recycle_bin`,
  `delete_directory`; plus `package_findings` linked to the existing findings
  table and `dependency_dirs` for the `node_modules` cleaner.
- `src/app/job_runner.*` (queue, resource classes, persisted job state),
  `src/app/scan_profiles.*`, `src/app/scheduler.*`, `src/app/notifications.*`
  and `src/app/tray.*`: shared by manual, scheduled and background runs.
- `src/app/elevation.*`: UAC relaunch, limited-mode capability flag, DLL-loading
  hardening. `src/core/maintenance_commands.*`: the allow-list and argument
  validation (pure, unit-tested). `src/app/maintenance_controller.*` runs the
  allowed tool with `QProcess` and streams output to the log view and a file.
- `src/platform/fs_engine/`: §18 enumeration (MFT/USN and directory APIs),
  disk-type detection, reader pool, CNG hashing, hash cache, pipeline queues.
- `src/platform/installed_apps.*`, `src/platform/leftovers.*`: §16 inventory and
  candidate detection; `src/response/registry_backup.*`: export, delete and
  restore of registry keys with journal entries.
- `src/storage/004_automation.sql`: `scan_profiles`, `schedules`, `jobs`,
  `notifications`, `maintenance_runs`, `hash_cache`, `leftover_items`,
  `registry_backups`.
- Pages from §15 (Dashboard, Scan center, Schedules, Storage usage, Duplicates,
  Storage & caches, AI history, Logs, `node_modules`, App leftovers, Packages, System health,
  Action log) with layout tests at all eight sizes and both scales.
- One shared `BatchConfirmDialog.qml` for every batch removal.

### Tests required before enabling any action

Synthetic fixtures only: equal size/different bytes, same first/last 64 KiB with
a differing middle, hard links, junction/symlink, Unicode/long paths, locked
file, file changed between scan and action, kept copy deleted or changed before
action, all-copies selection rejected, tie-break determinism for every strategy,
cross-drive grouping (two temporary VHD/subst roots where possible), cancellation
and resumable counts, catalog schema validation, path templates resolving outside
the profile rejected, running-process skip, in-use file skip, Recycle Bin
unavailable fallback, and journal recovery after interruption.

## Delivery phases and acceptance gates

### M0 — Initialization (completed)

Build portable core tests with the installed MSVC toolchain; validate schema against
SQLite; provide Qt shell source, local database bootstrap, clear empty states, and
repeatable instructions. Qt 6.8.3 is installed and compiled.

### M1 — Qt environment and local inventory

Select/pin a supported Qt kit, compile/run/lint the shell, verify small and wide
layouts and accessibility. Implement worker lifecycle, chosen-root inventory,
streaming SHA-256, cancellation, progress models, and persisted scan observations.
Acceptance: synthetic 0-byte/large/Unicode/locked/changed/reparse/overlapping-root
fixtures, correct extension totals, bounded memory, responsive cancellation.

Implementation started: `src/app/scan_controller.*` defines a Qt worker-thread
folder inventory and QML-facing models for totals, extension rows, and recent file
observations. It writes scans, file contents, file observations, and extension
statistics into SQLite. The worker records read/hash failures instead of emitting
partial digests. Qt 6.8.3 is installed and the GUI is compiled. Responsive UI
regression tests use synthetic models. Disposable worker fixtures cover empty,
Unicode, multichunk, locked, repeated hashes, hard links and cancellation; large
drive performance and adversarial concurrent traversal qualification remain open.

### M2 — Evidence and upstream parity

Implement indicator validation/provenance and each upstream module. Compare clean,
hit, referenced, blocked, partial, locked/corrupt, and unsupported fixtures against
the reference. Add optional pattern engine behind a capability check. C++ YARA or
prebuilt YARA-X C bindings must pass equivalent rule fixtures before claiming parity;
building YARA-X itself may introduce a Rust build dependency. Preserve rule licenses.
Acceptance: report/coverage parity, no network requests, no credential-value output,
and read-only source artifacts. Hash-history matches must not elevate verdicts.

### M3 — User response

Implement scoped ignore, protected quarantine storage, restore and action journal;
only then permanent delete. Acceptance: changed file, rename race, hard link,
reparse path, access denial, DB commit failure, disk full, copy corruption, crash at
each boundary, restore collision, and restart recovery. Test only disposable files.
Buttons remain disabled for non-file evidence and unsupported platforms.

### M4 — Passive network investigation

Implement snapshots, process correlation, IOC findings, table/timeline and graph.
Acceptance: IPv4/IPv6, listeners/UDP, PID reuse, disappeared endpoints, limited
permissions, stale snapshots and short-lived-connection coverage messages. Validate
against a controlled local test service; no external scanning.

### M5 — Optional telemetry and map

Add a separate user-started capture provider if supported and an offline map adapter.
Acceptance: actual event-derived counts, missing/corrupt geo data, private IP handling,
no unsolicited egress, redaction, retention, and transparent capture permissions.

### M6 — Packaging and platform validation

Signed release process and dependency/license inventory; Windows installer/portable
directory using windeployqt; Linux packages built/tested against chosen distributions;
Android APK/AAB with imports and permitted capabilities. GUI packaging is not a
single dependency-free executable. Mac/iOS require a separate Apple build environment.
Validate each supported OS with disposable profiles; publish only tested capabilities.

**Status 2026-11-10: Windows part done, not verified on a clean machine; M6 stays open
for the rest.** `docs/THIRD_PARTY.md` inventories Qt 6.8.3 modules (LGPLv3, dynamic
linking), SQLite, the MSVC runtime, Apache-2.0/CC0/rule licences and the optional YARA-X
kit, and ships as `THIRD-PARTY-NOTICES.md` (Start menu link added). `package.ps1` and
`installer.ps1` read the version from `CMakeLists.txt`; the package keeps only the SQLite
Qt SQL driver. All runtime assets (indicators, cleanup rules, map, font, brand, schema
migrations, research rules) are compiled into the executable as Qt resources, so no loose
asset folder is needed. The app creates no scheduled task (M20 phase 2 not built), so the
uninstaller removes only the HKCU Run value. The portable folder passes
`--smoke-test` with Qt off PATH and the setup compiles with Inno Setup 6. Not done or not
verified: running the installer (fresh/upgrade/repair/downgrade/uninstall on a clean VM),
code signing (no certificate; everything is unsigned), the LGPL-3.0/GPL-3.0 full texts and a
Qt source-offer notice in the package, a legal review, and Linux packages, Android APK/AAB
and Apple builds (all still open).

## Roadmap for planned features (order of work, updated 2026-11-09)

Milestones are ordered so shared foundations come first, read-only features come
before any feature that changes files, and automation comes after the things it
automates. Each milestone ships with tests and doc updates before the next starts.
M2, M5 and M6 above remain open and are not replaced by this list.

| # | Milestone | Depends on | Changes files? |
|---|---|---|---|
| M7 | False-positive fix (signature-aware rules) and Mark as safe (§24) | — | No |
| M8 | Navigation regroup, Dashboard, Scan center, job runner, profiles | — | No |
| M9 | Administrator mode (§17), per-machine installer with upgrade detection (§23) | M8 | No |
| M10 | Fast parallel scan engine (§18) and adaptive resource governor (§20) | M8, M9 | No |
| M11 | Notification center, tray icon, background mode, toasts | M8 | No |
| M12 | HTML reports with system details and full paths (§22) | M8 | No |
| M13 | Storage usage analyzer: largest files/folders, by type, by size (§19) | M10 | No |
| M14 | Duplicate finder (scan + review + Smart select preview) | M10 | No |
| M15 | Storage & cache scan, AI history, old logs | M10 | No |
| M16 | `node_modules` and dependency-folder finder | M10 | No |
| M17 | Uninstalled-app leftovers (read-only) | M9, M10 | No |
| M18 | Malicious / obfuscated package scanner | M10 | No |
| M19 | Batch removal popup, Recycle Bin/permanent delete, registry backup/restore, journal | M13–M18 | Yes |
| M20 | Schedules (in-app first, then optional Task Scheduler) | M8, M11 | No |
| M21 | Watched folders (optional) | M11, M20 | No |
| M22 | System health checks (read-only) with live logs | M9, M11 | No |
| M23 | System repair actions and guided wizard | M22 | Yes (Windows tools) |
| M24 | UI polish: title bar, command palette, spacing, components, list lag (§21) | all | No |
| M6 | Packaging rerun with new features, installer, signing | all | — |

### M7 — False-positive fix and Mark as safe

§24: narrower double-extension rule, catalog signature check, Microsoft-signed
system files downgraded to informational for name-only heuristics, Mark as
safe by SHA-256 with bulk trust, Trusted files management, IOC override
warning, optional VirusTotal link, schema migration and tests.

**Status 2026-11-09: implemented on `feat/m7-false-positive-trust`.** Core rule
unit tests, schema tests, backend fixtures (trust across paths, IOC refusal,
rescan, revoke, export/import, changed content, offline Microsoft signature on
`kernel32.dll`) and the four UI layout runs pass. Not yet verified: the new
dialogs and buttons by hand in the running app, and a real whole-drive rescan
confirming the WinSxS false positives are gone.

### M8 — Navigation, Dashboard, Scan center, job runner

Grouped sidebar, Dashboard tiles with empty states, Scan center cards, built-in
and custom profiles, job runner with queue/pause/cancel/persisted state, running
jobs panel. Existing collectors move behind the job runner unchanged.
Acceptance: launch runs no scan; each scan type starts only from its button;
profiles validate; layout tests for every new page at all sizes and scales.

**Status 2026-11-09: implemented on `feat/m8-scan-center`.** Portable
`src/core/scan_profiles.*` (built-in Quick/File system/Deep/Network profiles,
validation, job planning with explicit skips), schema version 4 (`scan_profiles`,
`jobs`; unfinished jobs become `interrupted` on restart), `JobRunner` queue with
cancel and persisted results, Scan center page, Dashboard built from saved data,
grouped sidebar, profile commands in Ctrl+K, and every check (including Network
refresh) routed through the queue. Pause applies to the file inventory only; the
other collectors support cancel, not pause. Not yet checked by hand in the app.

### M9 — Administrator mode

UAC relaunch at launch, limited mode when declined, "Restart as administrator",
DLL-loading hardening, per-machine Program Files installer with §23 upgrade
detection (upgrade/repair/downgrade, per-user → per-machine move, clean app
shutdown, stale-file removal, database backup before migration), admin-only features
gated by a single capability flag. Acceptance: both modes start; limited mode
disables and labels admin features; no silent elevation.

**Status 2026-11-09: implemented on `feat/m9-admin-mode`.** `src/app/elevation.*`
(token check, UAC `runas` relaunch with `--elevated-relaunch`, the relaunched copy
waits up to 15 s for the workspace lock, `SetDefaultDllDirectories`, Program Files
check), header "Administrator"/"Limited mode" control, Settings section with the
launch-prompt switch and a warning when running elevated from a user-writable
folder; database copied to `*.v<old>-<time>.bak` before any migration; installer
switched to per-machine with upgrade/repair/downgrade detection, per-user copy
removal and stale Qt-folder cleanup (script compiles with ISCC 6). Not verified:
the UAC prompt and both modes by hand, and installer runs on a clean VM.
Admin-only features (repairs, Windows log folders) arrive in later milestones and
will check `elevation.elevated`.

### M10 — Fast scan engine

Pipeline, MFT/USN and directory-API enumeration, SSD/HDD-aware readers, CNG
hashing, hash cache, writer thread, batched UI updates, and the §20 governor
(CPU/RAM/disk/power/GPU detection, self-tuning concurrency, memory budget,
EcoQoS background work, UI heartbeat watchdog, Settings → Performance). Acceptance: same counts
and hashes as the current scanner on synthetic trees, cancellation within a
bounded time, bounded memory, recorded benchmarks.

**Status 2026-11-09: partly implemented on `feat/m10-fast-engine`.**

Done: portable `resource_policy` (readers follow physical cores minus one, disk
type, battery, background priority, memory budget, Settings cap);
`system_profile` (cores, RAM, power, SSD/HDD via seek-penalty query, DXGI
adapters for display); bounded parallel hashing pipeline with backpressure and a
single database-owning thread; `FindFirstFileExW` large-fetch enumeration that
checks each folder's ancestry once instead of per file; per-scan prepared
statements; hash cache (schema 5, file ID + size + modified/created time; Deep
scans and a Settings switch bypass it); incremental, batched findings list (no
whole-list reset per finding); UI-stall watchdog; Settings → Performance.
Measured on this machine: 2,000 small files 2.1 s → 0.94 s; 24 × 8 MiB files
1.58 s → 0.60 s with automatic readers (files in OS cache).

Not done yet (moved to a follow-up): MFT/USN-journal enumeration, Windows CNG
hashing (Qt's SHA-256 is still used), adaptive add/remove of readers while a
scan runs, EcoQoS/low I/O priority for background jobs (no background jobs exist
until schedules, M20), and HDD/cold-cache benchmarks.

### M11 — Notifications and background mode

`notifications` table, bell and notification center, tray icon and menu,
close-to-tray and start-with-Windows settings (off by default), coalesced toasts
without paths, per-type settings and quiet hours.

**Status 2026-11-09: implemented on `feat/m11-notifications`, except
start-with-Windows** (an elevated app needs a Task Scheduler entry; moved to M20
schedules). Portable pop-up policy (per-kind switches, minimum severity, quiet
hours wrapping midnight, 10 s pop-up gap); schema 6 `notifications` (known kinds,
bounded title/body, no path column; 500 rows kept); `NotificationCenter` fed by
finished scans, items to review, published-indicator matches, failed checks and
file-action results; header bell with unread dot and panel; Settings section;
close-to-tray (off by default); `QSystemTrayIcon` with Open / Start quick scan /
Stop all checks / Quit, status tooltip and clickable pop-ups that open the
related page. Qt Widgets is linked into the executable only. Native Windows
toast actions (AppUserModelID) are not used; Qt's tray balloon is. Not verified
by hand: tray icon, pop-ups and hide-to-tray on this desktop.

### M12 — HTML reports

§22: self-contained HTML report with header, system details (with redact
option), summary, findings with complete paths, coverage, per-scan-type details
and actions; escaping, CSP and snapshot tests. New scan types add their sections
as they are built.

**Status 2026-11-10: implemented on `feat/m12-html-reports`, except the optional
full file inventory and CSV export.** Review → Export report opens a choice of
HTML (default) or JSON; HTML has a redact switch. The report is written by a
portable core writer (`src/core/html_report`) that streams to the file, escapes
every value, shows bidirectional overrides and control characters as visible
`[U+XXXX]` markers, sets `default-src 'none'` CSP and embeds only the logo as a
data URI. System details come from local reads (registry edition/build, CPU,
memory, drives with file system and SSD/HDD, graphics). Sizes, first/last seen
and the action journal come from the database; per-type details cover file
types and network observations. Tests: golden snapshot, hostile names, redact
everywhere (including inside paths), no web references, and a 60,000-finding
report with bounded writer memory. Not verified: opening and printing real
reports in browsers by hand. The full inventory (all observed files) and CSV
export are deferred; reports include all loaded findings (file scans load up to
1,000) and per-extension totals.

### M13 — Storage usage analyzer (read-only)

§19 views on the M10 engine: largest files and folders, by type, by size range,
logical vs on-disk size, paged virtualized lists. Remove buttons disabled until
the batch removal milestone.

**Status 2026-11-10: implemented on `feat/m13-storage-usage`, with these
differences from §19.** A new *Storage usage* page (Clean up group) measures a
chosen drive or folder on a low-priority worker thread. It lists directories
with `GetFileInformationByHandleEx(FileIdBothDirectoryInfo)`, so names, sizes,
allocation, times and file IDs come without opening any file. Views: largest
files (top 500 with type, size-range, age and path filters), folders (drill-down
with breadcrumbs plus the 100 largest anywhere), by type (11 extension-based
categories) and by size (five ranges plus folders with the most small files).
Logical size and size on disk are both shown; hard links are counted once on
NTFS; sparse and compressed files use `GetCompressedFileSizeW`; cloud
placeholders count their on-disk size and are never opened; junctions, links
and cloud folders that would download a listing are not followed; unreadable
folders are listed as not counted and the total is marked incomplete. Rows can
be shown in File Explorer or have their path copied. Differences: results are
kept in memory for the session (bounded lists: 500 largest, 200 per type or
range) instead of paged from SQLite, so they are not saved; enumeration is a
single directory walker, not MFT/USN (still an M10 follow-up); there is no
treemap; nothing is selectable for removal yet (M19). Not verified: whole-drive
runs on this PC, OneDrive placeholders, and the page by hand.

### M14 — Duplicate finder (read-only)

§8 pipeline on the M10 engine, default exclusions, hard-link handling, review
page, Smart select preview with the keep-one invariant. Remove buttons disabled.

**Status 2026-11-10: implemented on `feat/m14-duplicates` (read-only).** A
*Duplicates* page searches one folder, one drive or all fixed drives. Pipeline:
metadata listing (shared `platform/dir_listing`, also used by Storage usage),
default exclusions with toggles (secrets, dependency/build folders, whole code
projects, Windows/Program Files/AppData/tool folders) and a minimum size
(64 KiB default), same-size grouping, hard links collapsed by volume serial +
NTFS file ID, a quick check of the first and last 64 KiB, then full SHA-256 on a
bounded reader pool sized by the M10 resource plan, reusing `hash_cache` when
file ID, size and times still match. Cloud placeholders are never opened.
Unreadable, locked and changed files and skipped folders are listed under
Coverage, not treated as unique. Keep/remove marks live in a C++ model that
refuses any change leaving a group with no kept copy. Smart select offers keep
newest (default), keep oldest, shortest path, preferred folders and "remove from
Downloads/Desktop/Temp first", with the stated tie-breakers and timestamp
caveat; copies in protected locations or whose content has an open finding are
never marked. Filters: drive, folder text, extension, minimum size. Not done:
the byte-for-byte check before removal and the removal itself (M19); results
are kept in memory, not paged from SQLite; files under `%TEMP%` count as
protected because Temp sits inside AppData. Not verified: whole-drive runs on
this PC and the page by hand.

### M15 — Storage & cache scan, AI history, old logs (read-only)

§9 rule catalog with verified paths, size-only scan, running-process skip, AI
history list with filters, old logs tab (Windows, apps, this app).
Remove buttons disabled.

**Status 2026-11-10: implemented on `feat/m15-cleanup-scan` (read-only).** A
*Storage & caches* page (Clean up group, after Duplicates) runs every rule of
`assets/cleanup/rules.json` (embedded as `:/cleanup/rules.json`, schema
`zeroday.cleanup-rules` version 1, 45 rules) on a low-priority worker thread.
The catalog is parsed strictly (unknown fields and wrong types are errors) and
validated in `core/cleanup_policy` (ids, groups per view, `%VAR%` templates with
no traversal, caches/history kept inside the user profile, globs, ages, `.exe`
owner names, guidance for `report_only`); an invalid catalog disables the scan.
Each rule records whether its folders were seen on the development PC
(`verified`) and a provenance note; unverified layouts are labelled in the UI.
Folders are listed with the shared metadata-only `dir_listing`; links and
junctions are counted but never followed, cloud placeholders are not opened,
settings/credential/key files are never counted, and files newer than a rule's
minimum age are reported separately. Caches rules whose owning executable is in
the process snapshot are skipped with the process named; history and log items
of a running app are listed but not selectable. The Recycle Bin size comes from
`SHQueryRecycleBinW`. Views: caches (per-rule totals, item counts, oldest and
newest times; cache and regenerable rules selected by default), AI history
(Claude Code transcripts and file checkpoints, Codex sessions; filters for app,
age, size and name/folder text; nothing pre-selected) and Old logs (Windows,
app and ZeroDay Scanner groups; age filter defaulting to 30 days; this app's
current log is never selectable; event logs report-only). Selections live in
C++ models; the remove button is disabled until M19. Differences: the generic
`*.log`/`*.etl`/`*.dmp` search under AppData/ProgramData, superseded extension
versions, message counts and first activity of sessions, user-added custom
folders and the log retention setting are not built; files in use are only
detected at removal time (M19); results are kept in memory, not in SQLite;
this app writes no log file yet, so the protected current log is the path a
future logger will use (`<data folder>\logs\zeroday.log`). Not verified: a scan
of this PC's real profile, Windows log folders in administrator mode, MSIX
(Store) Claude cache folder names, and the page by hand.

### M16 — `node_modules` finder (read-only)

§11 top-level discovery, lockfile checks, link-safe sizing. Remove buttons disabled.

**Status 2026-11-10: implemented on `feat/m16-dependency-folders` (read-only).** A
*node_modules* page (Clean up group, after Storage & caches) searches one folder,
one drive or all fixed drives on a low-priority worker thread with the shared
metadata-only `dir_listing`. Discovery stops at the first dependency folder on
each path, so nested `node_modules` are measured as part of it; Windows,
Recycle Bin, System Volume Information and Recovery at a drive root and `.git`,
`.svn`, `.hg` anywhere are not searched (counted under Coverage). The optional
extras of §11 (`.next`, `.nuxt`, `.turbo`, `.parcel-cache`, `__pycache__`,
`.pytest_cache`, `.mypy_cache`) are off by default behind a toggle. Each row
shows the project folder, size, size on disk, file count, the lockfiles beside
it (`package-lock.json`, `npm-shrinkwrap.json`, `yarn.lock`, `pnpm-lock.yaml`,
`bun.lockb`, `bun.lock`), `package.json` presence, a package-manager guess
(lockfile first, then `.pnpm`/`.modules.yaml`, `.yarn-state.yml`/`.yarn-integrity`,
`.package-lock.json` markers), the re-create command and a "last changed" time
(newest of the folder, any entry inside, `package.json` and the lockfile).
Warnings: no lockfile, no `package.json`, several lockfiles, pnpm layout (files
are hard links into pnpm's store, so removal may free less), partly measured.
Sizing never follows junctions or symbolic links, never opens files, counts
each NTFS hard link once per folder and once in the total, and flags files
hard-linked between two listed folders. Unreadable folders inside make the row
"partly measured" and the search incomplete. Policy lives in
`core/dependency_folders` (portable, unit-tested). Keep/remove marks live in a
C++ model; nothing is pre-selected; "Mark all shown" skips folders without a
`package.json`, which can only be ticked one by one (§11 "unless the user ticks
them explicitly"). Filters: drive, kind, not changed in N days, minimum size,
path text; sort by size, least recently changed or path. Differences from §11:
folders under Windows, Program Files, ProgramData, AppData or an editor's
`extensions` folder (global npm, Electron apps, VS Code extensions) are listed
but never selectable, because a project install does not re-create them;
`npm-shrinkwrap.json` and `bun.lock` were added as lockfiles; last-access time
is not used (Windows does not update it reliably); hard links into a store
outside the listed folders (pnpm) cannot be detected without opening files, so
they are only warned about; results are kept in memory, not in a
`dependency_dirs` table; removal is M19. Not verified: whole-drive runs on this
PC, real pnpm/Yarn/Bun projects, cloud-synced projects, and the page by hand.

### M17 — Uninstalled-app leftovers (read-only)

§16 installed-app inventory, candidate detection with confidence and reasons,
protected list. Remove buttons disabled.

**Status 2026-11-10: implemented on `feat/m17-leftovers` (read-only).** A
*Leftovers* page (Clean up group, after node_modules) runs on a low-priority
worker. It reads, with `KEY_READ` only, the Uninstall keys (HKLM 64-bit and
32-bit views, HKCU), the vendor keys under `HKCU\Software` and `HKLM\SOFTWARE`
(both views), the Run/RunOnce values, the service `ImagePath` values and the
image paths of running processes, and lists the direct child folders of Program
Files (both), ProgramData, AppData Roaming/Local/LocalLow. Folder sizes use the
shared `dir_listing` (links are never followed, nothing is opened). Rules live
in `core/leftovers.*` (no Qt): name normalisation and whole-word matching, a
protected list (Windows, Microsoft, drivers, `Common Files`, Java/.NET/VC++
runtimes, OS folders and keys), orphan detection (install folder and uninstall
target both missing) and confidence: High for an orphan uninstall entry or a
Run entry whose target is missing (and for a name this app saw installed
earlier, not recorded yet); Medium for a folder or key named like an orphaned
entry's name or publisher; Low otherwise (warned, never marked by "Mark all
shown High"). Anything matching an installed app or its install folder, or that
a service or Run entry starts a file from, is not offered and only counted; a
folder holding a running program is listed as protected and cannot be marked.
Marks live in `LeftoverModel` (C++), nothing is pre-selected, and the remove
button is disabled and labelled for the batch removal update. Differences from
§16: scheduled tasks, MSI product and Store/AppX inventories, broken shortcuts,
shell extensions and file associations are not checked (shown as coverage gaps;
MSI and Store apps still appear in the Uninstall keys when they register
there); there is no "seen installed earlier" history yet, so no folder is rated
High from history; hard links inside a folder are counted per name; results are
kept in memory. Removal, registry backup/restore and revalidation are M19. Not
verified: a scan of this PC's real registry and folders, administrator mode, and
the page by hand.

### M18 — Package scanner

§10 signals, offline IOC list, YARA-X rule pack, Packages page, inert fixtures.
Per-file quarantine uses the existing response service.

**Status 2026-11-10: implemented on `feat/m18-package-scanner` (static, read-only).**
A *Packages* page (Scan group, after Scan center) scans npm `node_modules`
(scoped, nested and the pnpm store), Python `site-packages` (package folders,
loose `.py`/`.pth`, `dist-info` names) and VS Code/Cursor extension folders, plus
the install scripts of project `package.json` files, on a low-priority worker.
Rules are in `core/package_rules.*` (no Qt) and documented in
`docs/PACKAGE_SCANNER.md`: install-time execution, decode-then-execute,
sensitive access plus egress, native drop, Python `.pth` execution, `_0x`
identifiers, long encoded literals (bounded in-memory decode for display only),
typosquat names against a bundled popular-name list, and an offline IOC list
(`assets/indicators/package_iocs.txt`, loader and provenance header). **The bundled
IOC list contains only four labelled synthetic test entries and detects nothing in
the wild; the page says so.** Files are read through reparse-safe handles within
caps (1 MiB per file, 300 files and 12 MiB per package, 2 GiB total); anything
skipped is a coverage gap. Medium and high packages write findings through the
existing tables (scan, `file_contents`, `file_observations`, `findings`,
`coverage`; no schema change) and join the live Findings list, so each file can be
trusted, ignored or quarantined with the existing response service. Differences
from §10: heuristics never exceed `medium` ("needs review"; the plan's "high" for
combined strong signals was dropped because only an IOC match may be high);
weak-only packages stay on the Packages page and create no finding; no YARA-X
rule pack (the pattern engine has no per-file API); global npm/pnpm/yarn stores
are scanned only when chosen as a folder; wheels, `.vsix` and archives are not
opened; whole-package removal waits for M19. Not verified: a scan of this PC's real
packages (so no real false-positive rate), the page by hand, quarantine of a
finding end to end (only eligibility is tested), real IOC data.

### M19 — Batch removal

Shared confirmation popup with the permanent-delete checkbox, Recycle Bin and
permanent delete services, link-safe directory removal, registry export-before-
delete with restore, cleanup journal and recovery. Enable the buttons from
M13–M18 only after their action tests pass.

**Status 2026-11-10: implemented on `feat/m19-batch-removal`.** Policy lives in
`core/removal_policy.*` (no Qt): the owner-approved source allow-list (each page
removes one kind of target), the popup gate, the per-item plan (Recycle Bin,
permanent, registry backup-then-delete, or skipped for a drive without a Recycle
Bin), path containment, registry key shapes and the journal states. The service
`response/removal_service.*` runs a confirmed batch on a worker thread, one item
at a time: every item is journaled `pending` in one transaction first, `started`
right before it is touched and with its outcome after; `recoverRemovalJournal`
turns `started` into `interrupted` and `pending` into `skipped` and never repeats
an action. Revalidation is handle-based: ancestors are held without
`FILE_SHARE_DELETE`; files are opened with `FILE_FLAG_OPEN_REPARSE_POINT` and
`FILE_SHARE_READ` (a file another program writes is "in use" and skipped) and
must match the listed size and modification second, have one link, resolve to the
same path and stay inside the confirmed root; duplicates are hashed again and
compared byte for byte with the kept copy. Permanent delete uses POSIX-semantics
disposition on the handle; the Recycle Bin uses `IFileOperation` with an
`IFileOperationProgressSink` that refuses any item the shell would delete
without recycling, and the result is checked on disk. Folder removal
(`node_modules`/§11 extras, leftover folders) opens each child by name without
following links, removes junctions and symlinks as links, clears read-only only
inside the root, and keeps the folder if anything could not be removed (reported
as partly removed). Cache rules remove only files of their folders that match the
rule and its minimum age (settings names, newer files, links and folders stay)
and are skipped while the owning app runs. Leftover keys (vendor keys and
uninstall entries) are exported to a JSON backup in `<data>\registry-backups`,
read back and compared with a second live read, deleted in the exact registry
view only if unchanged, and restorable from the Leftovers page (restore never
overwrites an existing key). Leftover items are re-assessed against a fresh
inventory (installed apps, services, Run entries, processes) right before
removal. Migration `007_cleanup_journal.sql` adds `cleanup_batches` and
`cleanup_actions` (schema version 7). Differences from the plan: Packages keep
per-file quarantine only, because a single package folder is not an approved
batch-removal source (the page says so and points to the node_modules page);
Storage usage picks are limited to the listed largest files (no folder picks);
startup (Run) entries are registry values and are not removed; emptying the
Recycle Bin rule is not offered; a "volume without a Recycle Bin" is any drive
that is not a fixed disk (the shell sink is the second gate); removed rows stay
listed until the next search; there is no separate Action log page (the popup
shows the results and Leftovers lists restorable keys); journal retention controls
are not built. Not verified: Recycle Bin moves (no test touches the developer's
Recycle Bin), removable drives, locked-file skips with real apps (only a synthetic file held open by the test), administrator-mode
removal under Program Files/ProgramData/Windows logs, HKLM keys, very large
trees, and the pages by hand.

### M20 — Schedules

Schedules page, in-app scheduler, idle/AC/full-screen/missed-run rules, then the
optional Task Scheduler task. Schedules start only read-only profiles.

**Status 2026-11-10: implemented on `feat/m20-schedules` (phase 1 only).** Policy
lives in `core/schedule.*` (no Qt, no clock): next-run computation for daily,
weekly (day mask) and interval cadences through an injected `TimeZoneRules` (a
skipped local time such as a 02:30 spring-forward runs once after the gap; a repeated
local time runs once, at its first occurrence), the run conditions (idle for 5
minutes, AC power, no full-screen app or presentation: a condition that was asked for
but cannot be read counts as not met) and the decision rule. A due slot stays valid
for 2 hours; inside it an unmet condition only delays the run, after it the slot is
"missed" and the per-schedule rule applies (run when possible, one run and no backlog,
or skip). Every handled slot moves the schedule's anchor, so a slot never runs twice,
and editing or re-enabling a schedule never replays earlier slots. `ScheduleController`
(`src/app/`) persists schedules (migration `008_schedules.sql`, schema version 8),
checks them every 30 s with a `QTimer` and starts the named profile through the
existing `JobRunner` (one at a time: it waits while another scan runs), only while
the app runs, window or tray. Only built-in or saved profiles made of the read-only
checks can be named (`profile_checks_schedulable` pins that list), and a schedule
cannot name a removal, quarantine or repair. A skipped or failed-to-start run posts
one counts-only notification (kind `check_failed`, no path); a finished run reuses the
existing "Scan finished" notification and stores its summary as the last result; a
run still going when the app closed is shown as interrupted at the next start. The
Schedules page (Scan group, after Packages) creates, edits, enables and deletes
schedules and states what they can and cannot do. "Start with Windows" (Settings) is
a per-user HKCU Run entry (`--background --no-elevate`): off by default, created only
after a confirmation dialog (`StartupController::enable(false)` writes nothing), shown
and removable in Settings, behind a `StartupBackend` interface so tests use a fake;
`--background` starts the window hidden in the tray (never hidden without a tray
icon) and the app runs in limited mode. The installer's uninstaller removes the Run
value. Differences from the plan: the Task Scheduler task (phase 2) is not built, and
a Run entry was used instead of a task, because a highest-privilege task would start
the app elevated at sign-in without a UAC prompt, which AGENTS.md forbids; monthly,
once-only and at-login schedules, a maximum run time, pause on battery saver, the
tray "Pause all jobs" item and the Dashboard "next run" line are not built (the next
run is shown on the Schedules page). Not verified: a real sign-in start through the
Run key, the real Windows idle, power and full-screen readings (only the policy is
tested with injected states), DST on a machine set to a DST zone (tested with a
fake zone), the Schedules page by hand, and the installer script was edited but not
compiled with Inno Setup.

### M21 — Watched folders (optional)

User-chosen folders, bounded change queue, scan of new files, notifications.
Labelled as watched folders, not real-time protection.

**Status 2026-11-10: implemented on `feat/m21-watched-folders` (read-only).** Policy
lives in `core/watch_policy.*` (no Qt, no clock): `WatchQueue` is a bounded (1,000
files per folder), de-duplicated (case-insensitive path) queue with a debounce (a file
is released after 3 s without a new change; every change restarts the wait), batches
of at most 50, a bounded retry for files that cannot be opened yet (5 tries, then the
file is counted and a gap is shown) and an overflow flag; a full queue refuses new
paths and raises the flag instead of growing or dropping silently. `is_transient_file`
skips `.crdownload`, `.part`, `.partial`, `.download`, `.opdownload`, `.tmp`, `.temp`,
`.!ut`, `.filepart`, `.swp`, `.lock` and Office/editor lock names until the file is
renamed to its final name (the rename arrives as a new change). `watch_folder_problem`
refuses empty paths, drive roots, duplicates, parents or children of a watched folder,
and the app's own data folder. The OS side is `platform/folder_watch.*`:
`ReadDirectoryChangesW` (overlapped, recursive, 64 KiB buffer, one thread per folder),
chosen over `QFileSystemWatcher` because that is not recursive, does not name the
changed file and has a small handle budget. A zero-byte completion (system buffer
overflow) is reported as a lost-events coverage gap, never as "no changes"; removals
are not reported. The callback only fills a bounded inbox (4,096 events) that the
controller drains on the UI thread. `WatchController` (`src/app/`) persists folders
(migration `009_watched_folders.sql`, schema version 9, because paths are structured,
unique and need an enable flag per row; QSettings was not used), validates them with
`localPathProblem` (no network, remote or reparse roots) and the policy, and adds them
switched off. Settled files are re-checked for existence, links and readability and then
checked by the existing `FileScanWorker` with `setExplicitFiles` (same hashing, hash
reuse, rules, published indicators and persistence as the Scan center; one reader, a
background resource plan; each file is validated again with `localPathProblem` and the
app data folder is excluded inside the worker). Only one check runs at a time and it
waits while a Scan center scan or queued job runs; the queue keeps filling within its
bounds. Findings join the live findings list. Notifications are one counts-only summary
per 20 s quiet period (items need review / indicator match / files checked) plus one
notice when a coverage gap appears; no path is ever shown. Any gap (lost notifications,
full queue, locked files, a failed check, resuming after Pause all, a stopped watcher)
shows on the folder with a "Check folder now" button, which queues a normal read-only
check of the whole folder and clears the gap when it completes fully. The Watched folders
page (Scan group, after Schedules) states that this is not real-time protection and shows
per folder: watching / paused / error / not watching, last activity, files checked this
session, waiting, need review, could not be read, and the gap. Nothing in the feature can
quarantine, delete, move or repair a file. Differences from the plan: Pause all and the
per-session counters are in memory (Pause lasts until resumed or the app restarts);
the coverage gap is shown on the page and as a notification but is not written to a scan's
`coverage` table; no per-folder exclude list, no recursion toggle (subfolders are always
watched), nothing runs when the app is closed, and only Windows is implemented (other
platforms report "not available"). Not verified: a folder on a removable or network drive
that disappears while watched, a very large burst that overflows the real 64 KiB OS buffer
(overflow is tested through a hook and the queue bound through a small capacity), real
browser downloads, cloud-sync clients, the page by hand, and long soak runs.

### M22 — System health checks

Allow-listed runner, CheckHealth, ScanHealth, `sfc /verifyonly`, read-only
`chkdsk`, live streamed log and parsed progress, `maintenance_runs`.
Acceptance: the runner rejects anything off the allow-list.

**Status 2026-11-10: implemented on `feat/m22-health-checks` (read-only checks only).**
`core/maintenance.*` is the portable allow-list: four command ids
(`dism_check_health`, `dism_scan_health`, `sfc_verify_only`, `chkdsk_read_only`), each
mapped to a fixed argument vector (`/Online /Cleanup-Image /CheckHealth`, `/ScanHealth`,
`/verifyonly`, `X:`); a drive is exactly one ASCII letter (never `C:`, a path, UNC name,
switch or anything else) and the platform then checks it is a local fixed volume. It also
holds the exit-code and message reading (worded only as the tool states it; "no problems
reported", "problems reported", "no clear result", "did not finish", "stopped", "did not
start"; chkdsk codes 0-3 as chkdsk documents them), the progress parser (DISM bar, sfc
"Verification N% complete", chkdsk "Total: N%") and a streaming output decoder (UTF-16LE
with or without a BOM, UTF-8, OEM code page fallback, bare CR redraws, bounded lines).
`platform/maintenance_runner.*` starts the process with `CreateProcessW` on the absolute
`GetSystemDirectory()` file (no PATH, no `cmd.exe`, no shell), `CREATE_NO_WINDOW`, stdin
closed, only the two pipe ends inherited (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`), in a
kill-on-close job object so Stop also ends DISM's helper processes; it streams decoded
lines, with a 6 hour and 32 MiB ceiling. `MaintenanceController` (member of
`ScanController`) refuses anything unless administrator mode is on, one check is running
at most, an already running dism/sfc/chkdsk process is reported, and the drive is a fixed
local volume. Each run writes an app-owned log under `<app data>/maintenance-logs/`
(progress lines kept every 10 percent) and a `maintenance_runs` row (migration 010,
schema version 10; unfinished rows become `interrupted` at startup). A **System health**
page in a new **System** sidebar group (after Clean up, before Records) shows the four
read-only checks, a drive picker for chkdsk, a progress bar (indeterminate until the tool
prints a percentage), a bounded live view (2,000 lines, copy button, dropped-line notice),
the result as the tool stated it, the log file and the Windows `CBS.log`/`dism.log`
paths, history, and Repairs as "Coming next" text without buttons. In limited mode the
Run buttons are disabled with an explanation and a "Restart as administrator" button.
Stop is offered for all four checks: they are read-only, so ending the process does not
change Windows, and a stopped run reports no result. A finished check posts one
counts-only notification. Differences from the plan: no repairs, wizard or `/Source`
(M23); no separate Check/Repair tabs yet (Repairs is a text panel on the same page);
the progress bar is for the running check only; no log rotation (each run adds one file);
the tool binaries are not signature-checked before launch. Not verified: the real DISM,
sfc and chkdsk (tests use a helper program), the page by hand, and an elevated run.

### M23 — System repairs

RestoreHealth (with Windows Update disclosure and optional local source),
`sfc /scannow`, `chkdsk /f` and `/r` with restart scheduling and cancel
instructions, guided wizard. Manual acceptance on a disposable VM.

**Status 2026-11-10: implemented on `feat/m23-repairs`; real repairs not yet run (owner, disposable VM).**
`core/maintenance.*` gains a second, separate allow-list of four repairs
(`dism_restore_health`, `sfc_scan_now`, `chkdsk_fix`, `chkdsk_fix_bad_sectors`) resolved only
by `resolve_repair`; the M22 `resolve_command`/`run()` still resolve the four checks only, so
the read-only entry point cannot reach a repair. Vectors: `/Online /Cleanup-Image
/RestoreHealth` (optionally `/Source:WIM:X:\...\install.wim:N`, `/Source:ESD:...:N` or
`/Source:X:\mount\Windows`, always with `/LimitAccess`), `sfc /scannow`, `chkdsk X: /f`,
`chkdsk X: /r`. A source path must be an `X:\` local path of ASCII letters, digits, `\ . _ -`
only (no spaces, quotes, `..`, UNC or device forms), with the right extension and an index
1-999; the platform then checks it exists on a local (fixed, removable or optical) drive with
no reparse point, and a folder must contain `WinSxS`. `describe_repair` produces what the
confirmation dialog states (exact command, what changes, time estimate, network/Windows Update,
restart and `chkntfs /x X:` cancel instructions, stopping, AC power, answers to chkdsk's
questions); `confirmation_problem` requires the confirmed text to equal the command that will
run, a Windows Update acknowledgement for RestoreHealth without a source and a restart
acknowledgement for chkdsk. chkdsk gets fixed stdin answers: Windows drive `Y` (schedule at
restart); other drives `N` (never force a dismount) then `Y` (schedule if in use). New result
kinds worded as the tool stated them: `repairs_reported`, `not_repaired`,
`scheduled_at_restart` (migration 011 rebuilds `maintenance_runs` to allow them, schema
version 11; no "fixed"/"healthy" kind). Stop rules: checks always; RestoreHealth and
`sfc /scannow` never (no Stop button; the window and tray Quit refuse to close while a repair
runs); chkdsk only until it prints its first percentage. Repairs run outside the kill-on-close
job, with no time limit, and the 32 MiB output limit only stops recording. If the app is
forced to close anyway, the runner stops watching without killing the tool and the row is
marked interrupted at the next start. `core/repair_wizard.*` is the guided wizard state
machine (CheckHealth, ScanHealth, RestoreHealth only if DISM reported corruption or gave no
clear answer, `sfc /scannow`, `sfc /verifyonly` re-check, summary and restart suggestion);
every step needs a click, a repair step needs its confirmation, a step without a result stays
current until run again or explicitly skipped, and a skipped step is never counted as clean.
The System health page replaces "Coming next" with a **Repairs** section (warning-bordered,
"Changes Windows" badge) and a **Guided repair** section; one `RepairConfirmDialog` serves
both, including the RestoreHealth source picker. Differences from the plan: still one page
rather than Check/Repair tabs (separate sections); paths with spaces cannot be used as a
source; chkdsk answers are English `Y`/`N` (on other display languages chkdsk may not accept
them, and then it does not schedule and the result says so); a repair's log is flushed line by
line. Not verified: any real RestoreHealth, `sfc /scannow`, `chkdsk /f` or `/r` run (tests
use a helper program; the owner must run them on a disposable VM), Windows Update contact,
chkdsk's real prompts and scheduling, `chkntfs /x`, a real install image source, the page and
dialog by hand, and an elevated run.

### M24 — UI polish

§21: themed Linux-style title bar with native snap/resize behaviour, search-box
trigger and fuzzy command palette (Ctrl+K), spacing/density/typography audit,
header and scan-setup clean-up, Windows-style paths, consistent components and
the incremental findings list. Kept last by owner decision; the findings-list
fix may be pulled forward because it is small and isolated.

**Status 2026-11-10: implemented on `feat/m24-ui-polish` (presentation and window chrome only; no feature behaviour, file action or C++ policy changed).**
Built: a themed title bar (Adwaita-style round minimize, maximize/restore and close buttons, app mark and name,
breadcrumb, search box, theme toggle, Limited mode/Administrator, bell) that replaces the white system caption.
The window keeps its Win32 frame styles; `src/app/window_chrome.cpp` (a `QAbstractNativeEventFilter` in the
executable) answers `WM_NCCALCSIZE` (whole window is client area; maximized uses the monitor work area and leaves
1 px for an auto-hide taskbar) and `WM_NCHITTEST` (resize borders, caption drag with double-click maximize,
`HTMAXBUTTON` for the maximize button so Windows 11 can show snap layouts), and swallows the maximize button's
non-client click to toggle maximize itself while pushing hover/pressed into QML. The header search box now looks
like a search field with a "Ctrl K" hint and opens the palette; the palette has fuzzy matching (substring, then
scattered letters, word-start bonus), groups Recent / Pages / Actions / Scans / Settings, Up/Down/PageUp/PageDown,
Enter, Esc, and Ctrl+K works while a text field has focus. Density: new Comfortable/Compact setting (Settings >
Appearance, persisted, searchable in the palette) and tokens `titleBar`, `navRow`, `pagePadding`, `sectionGap`,
`cardPadding`; sidebar rows 38/32 px, title bar 46/40 px, card padding 20/16 px, stat value 26 px, app name on
one line, tabular figures for counts. The person icon and workspace menu were removed; their text moved to
Settings > About this workspace. User-facing paths now go through `Format.nativePath` (backslashes) on every page
and dialog, and the database path is passed in native form.
Differences from the plan: the "Scan setup" and "Progress" bullets were already replaced by the Scan center (M8)
and are unchanged; the findings-list lag (`ReviewRows::rebuild`) was not touched and stays open; the palette's
"Recent" group is kept for the session only; no before/after screenshots at all eight sizes were captured.
Investigated: `--smoke-test` with `QT_QPA_PLATFORM=offscreen` exits 0xC0000409 only because the deployed
`platforms\` folder has `qwindows.dll` and no `qoffscreen.dll`, so Qt aborts while loading the platform plugin (not a
defect in tray or window code; with `QT_QPA_PLATFORM_PLUGIN_PATH` pointing at the kit's plugins it exits 0).
Not verified: see docs/VERIFICATION.md (snap layouts flyout, Aero Snap by drag, multi-monitor DPI moves,
maximized insets and auto-hide taskbar on real displays, Windows 10 vs 11 shadow and corners, screen reader).

### M25 — Accessible selection and review workflows

**Status 2026-11-25: implementation in progress on `feat/m25-ux-safety-workflows`.**

The main window asks on every close whether to keep the app running in the
notification area or quit; the background choice is hidden when no tray is
available. A running Windows repair continues to refuse window and tray quit.
Batch membership uses square checkboxes in scan customization, finding trust,
storage, duplicate, cleanup, dependency and leftover rows. Switches remain only
for persistent binary settings. Saved scans add outcome filters and stable
newest, oldest and finding-count ordering.

Implemented 2026-11-25: the file inventory hierarchy is a bounded C++ tree model
with a virtualized Qt Quick `TreeView`; QML neither walks the filesystem nor
constructs the tree. Findings carry stored scan identifiers and can be scoped to
the loaded saved scan or the current scan.

### M26 — Windows image backup

**Status 2026-11-25: implemented with synthetic policy tests; real backup and recovery not run.**

The one-time, user-started Windows image backup uses a dedicated controller. The command is a fixed allow-list entry using
the absolute System32 `wbadmin.exe`; include all critical volumes, create a VSS
copy backup, require administrator mode and a destination that is not one of the
backed-up volumes, and show the exact destination, required free-space caveat and
WinRE recovery path in a confirmation. Stream and retain the tool's own output.
Never schedule it, never choose a destination, never run it from a cleaner, and
never describe it as an instant snapshot or as a replacement for tested restore.
Destination and command tests use synthetic inputs. At the owner's direction,
disposable-VM acceptance is not a delivery gate; the UI permanently discloses
that no restore drill has been completed, and no real backup was run in development.

### M27 — Protected locations, cache types and layout fixes

**Status 2026-12-10: implemented on `feat/m25-ux-safety-workflows` with synthetic
tests; not yet run against real drives.**

Owner request 2026-12-10: space scans must not list Windows or installed-program
files, so they cannot be removed by accident.

- `src/core/protected_locations.*` (portable): drive-root Windows/program/system
  folders and files, cache folder names, and an `Exclusions` set that refuses
  broad roots (a drive root, Users, the profile, Desktop/Documents/Downloads).
- `src/platform/scan_exclusions.*`: the PC's Windows, Program Files (all),
  ProgramData, `%LOCALAPPDATA%\Programs`, WindowsApps and every install location
  from the uninstall registry (read only).
- Storage usage and Duplicates never enter those folders, refuse a start inside
  one, and report them as "not scanned", never as measured or clean.
- Storage usage: Caches and temporary files and Logs types, sort (size, oldest,
  newest, name) and minimum-size filters over the bounded largest-file lists, and
  a read-only Empty folders list (no removal: not an owner-approved source).
- Leftovers: migration 012 `installed_apps_seen` stores display names, publishers
  and dates (no paths). A name seen earlier and no longer installed fills
  `known_uninstalled` (high confidence). An empty uninstall read never marks apps
  gone; users can clear the history from the page.
- Cleanup catalog version 2 (60 rules): researched additions from Windows Disk
  Cleanup categories and other cleaners. System locations in `%WINDIR%` stay
  report-only with Settings guidance.
- Layout: deterministic Badge sizing, collapsed-sidebar padding, grouped button
  icon/label, single-line label metrics; the layout test now fails on overlapping
  items and items spilling out of a row once a frame has rendered.

- Quit (owner report 2026-12-10: the process stayed alive after Quit): the close
  dialog calls `Qt.quit()`, `aboutToQuit` cancels every controller, and a detached
  watchdog ends the process 8 seconds after the event loop if worker threads have
  not stopped. Repairs and image backups still refuse Quit first.

- Duplicates (owner's C: run, 2026-12-10): a `package.json` in the profile made the
  whole profile a "code project". `DuplicateScanOptions::neverProjectFolders` (the
  profile and Users) and drive roots are never projects; hidden folders directly in
  the profile are tool data.

- Leftovers (owner report 2026-12-11: installed Claude, ChatGPT/Codex and Python were
  listed): Microsoft Store / MSIX packages from the per-user AppModel repository count as
  installed apps (`leftovers::store_package_apps`), and folders holding a PATH directory
  are never offered. Not covered: apps with neither an Uninstall entry nor a Store
  package nor a PATH entry (for example portable tools); they can still appear, with
  their confidence level and reasons shown.

- Space reporting (owner's C: cleanup, 2026-12-11: about 40 GB found by hand while
  Storage & caches showed a few MB):
  - Caches of running apps are sized and flagged "close and scan again".
  - Report-only rules are sized (with a `measure` flag to opt out, used for WinSxS).
  - Recent bytes skipped by a minimum age are shown.
  - Catalog version 3 adds the Chrome on-device model, the Claude desktop VM, and WSL
    and Docker disks.
  - Storage usage shows page, hibernation and swap file sizes with instructions.

- Removal journal review (2026-12-11) found permanent removals of a Qt SDK file
  (Duplicates) and Antigravity's settings (Leftovers). Duplicates now skips program
  files outside Downloads, Desktop and Temp (`dupes::Reason::program_file`). Leftovers
  treats `AppData\Local\Programs\*` and drive-root folders with an uninstaller as
  installed (`detectProgramFolders`). The owner declined blocking AppData files in
  Storage usage; picking there stays allowed.

Not done: real-drive acceptance of the exclusion list, verification of the
unverified cache rules on PCs that have those apps, and a duplicate-scan
integration test with a synthetic protected folder.

### Decisions recorded 2026-11-09

1. Batch removal is allowed with a confirmation popup; Recycle Bin by default,
   permanent delete via an opt-in checkbox. AGENTS.md "File actions" amended.
2. "Grok bot" is out of scope; other tools use custom folder rules.
3. AI chat history is offered with filters; the user picks what to keep/remove.
4. Duplicate finder excludes secrets (`.env` etc.), dependency/build folders and
   whole code projects by default.
5. Added: malicious package scanner (§10) and `node_modules` cleaner (§11).
6. Scans start only on the user's click; schedules and background runs are
   read-only. Added scan center (§12), schedules/notifications (§13), system
   health tools (§14) and navigation/dashboard (§15).
7. The app runs as administrator after a UAC prompt at launch, with a limited
   mode when declined; repair commands run directly with live logs (§17). The
   installer becomes per-machine. AGENTS.md amended.
8. Added: uninstalled-app leftovers with registry backup/restore (§16) and a
   shared fast parallel scan engine (§18).
9. Added: old Windows/app/ZeroDay logs in cleanup (§9) and a separate Storage
   usage tab for largest files/folders, file types and size ranges (§19).
10. Frontend stays on Qt Quick (owner decision); Electron/Tauri are not planned.
    UI fixes are collected in §21 and done last (M24).
11. Added: adaptive resource governor (§20). GPU is used for drawing the UI;
    scanning stays on the CPU unless a benchmark proves a GPU win.
12. Added: HTML reports with system details and full paths (§22), installer
    upgrade detection (§23), and a Git workflow: one branch per milestone,
    Conventional Commits, PR with green CI before merging.
13. Added: false-positive fix and Mark as safe (§24) as the first milestone (M7).
    Trust is a user disposition by exact SHA-256 that never hides a published
    indicator match; the app never contacts VirusTotal itself.

## Roadmap completion record (v0.2.0, 2026-11-10)

All planned Windows milestones M7–M24 and the Windows part of M6 are merged into
`main` and released as the unsigned pre-release **v0.2.0** (portable zip and Inno
Setup installer on GitHub Releases). Each milestone's status block above lists
what was built, deviations and what is not verified. Final run on `main` with the
optional YARA-X kit present: CTest 16/16, schema 27 OK, `--smoke-test` exit 0
(docs/VERIFICATION.md, "v0.2.0 release record").

Still open after v0.2.0 (not done, not claimed):

- M2 / M5 items that the milestone blocks above mark as open; M10 parts marked partial.
- M6: Linux packages, Android APK/AAB, Apple builds; code signing; full LGPL/GPL
  texts in the package and a legal review; trimming unused Qt Quick styles.
- Installer: fresh install, upgrade, repair and uninstall not yet run on a clean
  disposable VM; package not yet run on a PC without Visual Studio or Qt.
- Real-system acceptance: whole-drive scans, real Recycle Bin removal, admin-mode
  runs, real DISM/sfc/chkdsk repairs (owner, disposable VM only), Windows 11 snap
  layouts and multi-monitor title bar behaviour, screen reader and high contrast.
- Findings-list lag (`ReviewRows::rebuild`) left from M24; Task Scheduler (M20
  phase 2); GitHub Actions CI not yet run for these milestones.

## Dependencies and storage policy

Already found: MSVC 14.51, Windows SDK 10.0.26100, CMake/Ninja, WSL Kali, JDK 17.
The Qt 6.8.3 MSVC desktop SDK is installed. GUI baseline is Qt >= 6.8.
Keep the kit compatible with Windows 10; newer versions can change support.
Use prebuilt essential Qt modules and one architecture initially. Qt Creator is
optional. Android versions must match the chosen Qt release (some require JDK 21).
Do not assume Qt libraries, SQLite files, or debug caches fit a fixed size.
Avoid Qt WebEngine, cloud services, and full Qt-from-source builds for this project.

Pinned desktop kit installed locally: Qt 6.8.3 `win64_msvc2022_64` at
`C:\Qt\6.8.3\msvc2022_64`. The installed SDK is about 1.91 GiB before project
deployment outputs. `windeployqt` has staged a runnable desktop build under
`build\desktop-release`; that deployment folder is generated output, not source.

## Explicit non-goals for the initial release

Unknown-zero-day detection guarantees, live malware execution, credential decryption,
automatic remediation, active remote port scans, TLS interception, full packet payload
retention, silent privilege escalation, and Android desktop-equivalent private-data
access. Unsupported checks are shown as unsupported, never as successful scans.
Also out of scope: real-time on-access antivirus protection (kernel filter driver),
scheduled or automatic deletion, and running repair tools without a user click.

## Desktop interface redesign (2026-11-07)

The seven-page Qt Quick interface now uses a shared ink/teal theme, bundled IBM Plex Sans, Lucide vectors, responsive sidebar and command palette. Searchable/sortable file and finding views, cooperative inventory pause, reduced-motion/start-paused preferences, and confirmed verified vault-copy deletion are implemented. Existing collectors and evidence boundaries are preserved. See CHANGELOG-UI.md and docs/UI_VERIFICATION.md for the redesign scope and acceptance results.

## Professional interface system refresh (2026-11-25)

The current 17-page interface has a documented evidence-first design system in
`DESIGN.md` and `design-system/zeroday-scanner/MASTER.md`. Shared QML tokens,
panels, page headers, statistic cards, the sidebar and Dashboard now use quieter
neutral evidence surfaces with teal reserved for selection, primary actions and
keyboard focus. IBM Plex Sans, the original brand assets, both themes, compact
density, reduced motion and existing feature flows remain unchanged. This is a
visual hierarchy and accessibility refinement, not a new scanner capability.

## Windows distribution (2026-11-08)

Inno Setup installer (`installer/`, `scripts/installer.ps1`): per-user by default,
Windows 10 1809+/11 x64, app-local MSVC runtime, shortcuts, workspace-preserving
uninstall, opt-in `--software-renderer`. Not code-signed; clean-VM Windows 11
acceptance is still open. See docs/INSTALLER.md.
