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

## Desktop interface redesign (2026-11-07)

The seven-page Qt Quick interface now uses a shared ink/teal theme, bundled IBM Plex Sans, Lucide vectors, responsive sidebar and command palette. Searchable/sortable file and finding views, cooperative inventory pause, reduced-motion/start-paused preferences, and confirmed verified vault-copy deletion are implemented. Existing collectors and evidence boundaries are preserved. See CHANGELOG-UI.md and docs/UI_VERIFICATION.md for the redesign scope and acceptance results.

## Windows distribution (2026-11-08)

Inno Setup installer (`installer/`, `scripts/installer.ps1`): per-user by default,
Windows 10 1809+/11 x64, app-local MSVC runtime, shortcuts, workspace-preserving
uninstall, opt-in `--software-renderer`. Not code-signed; clean-VM Windows 11
acceptance is still open. See docs/INSTALLER.md.
