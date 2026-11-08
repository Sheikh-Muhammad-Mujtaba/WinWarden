# Interface redesign

## Audit before edits

High: action states and focus were inconsistent; drive capacity was hidden;
the primary action competed with inactive tiles; progress lacked context.
Files had no search, sort, selection or hash-copy workflow. Findings lacked
filters and a focused evidence view. Status was scattered and the profile
claimed an administrator identity that the backend did not establish.
Contrast, reduced motion and localization were not verified.

Medium: one 1,450-line QML file repeated styling and instantiated every page.
Promotional headers displaced investigation content. Typography, spacing,
radii and icon meanings varied. Nested scrolling and compact navigation
made navigation harder. Settings lacked grouping and reset. Empty states,
tooltips and keyboard actions were inconsistent.

Verification gap: the previous screenshots did not reproduce the reported
header overlap, but showed overly tall content. Previous tests covered 100%
and 150%, not 125%/200% or the new table and command interactions.

## Decisions

- Ink surfaces and teal accent; dark by default, with an equally complete light theme.
- Bundled IBM Plex Sans (OFL), Lucide 0.468.0 vector icons (ISC).
- Preserve the user's original raster brand mark. Navigation and controls use vectors.
- Minimum 840 x 640 logical pixels permits the requested below-900 compact layout.
- Unknown scan totals remain indeterminate; no guessed ETA or fabricated trends.
- Severity expresses review priority, not a malware diagnosis. Evidence remains visible.
- File actions retain the backend identity, content and journal checks. Deletion is
  irreversible; undo is offered only for reversible dispositions.

## Step 1 — shared design foundation

Added Theme.qml with runtime palettes, bundled typography, spacing, shape,
layout, motion and semantic tokens. Existing screens are migrated in step 3.

## Step 2 — controls and presentation state

Added reusable buttons, icon buttons, switch, combo/drive picker, segmented
control, search field, badges/tags, panels, progress, skeleton, empty state,
banner, toast, tooltip, confirmation dialog, sidebar item, page header and
data row. Focus, hover, pressed and disabled treatments share tokens.

Presentation adapters filter/sort the bounded live file model and merge loaded
report findings with inventory findings by ID. They do not query SQLite or
inspect files. Findings retain their original evidence and verdict.

## Step 3 — all screens

| Screen | Before | After |
|---|---|---|
| Overview | Tall promotional hero, competing action tiles, unexplained progress | Compact metrics, capacity-aware drive selection, explicit target, primary start, cooperative pause/resume, active-only cancel, elapsed/rate/bytes, labelled indeterminate progress |
| Files | Nested text rows with no sorting or search | Virtualized table, persistent column headings, search, sort, hover/selection, path tooltip, full hash copy, hash-history action and format counts |
| Findings | Repeated live/report cards | Deduplicated, filtered and sortable list; priority chips; evidence detail panel; reversible ignore and confirmed file actions |
| Network | Mixed diagram, map and text sections | Consistent toolbar, filterable virtual socket list with process/PID/endpoints, copyable communication paths, offline map and coverage |
| Quarantine | Basic restore rows and long journal | Virtualized entries/journal, explicit states, confirmed restore/delete-vault operations, restore shortcut after quarantine |
| History | Raw configuration JSON and uneven actions | Searchable saved scans, readable target/collector labels, report open/export, confirmed metadata removal and hash recurrence |
| Settings | Database/status text | Immediate appearance and reduced-motion settings, start-paused preference, reset confirmation, storage/privacy details and history controls |
| Shell | Fake administrator profile, D/L chip, alternate compact dropdown | Fixed breadcrumb header, local workspace menu, labelled theme control, Ctrl+K command palette, icon rail and anchored status footer |

The original supplied brand crop is retained. Lucide geometry is bundled as SVG
path data and rendered through Qt SVG at the screen's pixel ratio. This avoids
software-renderer clipping artifacts observed with Qt Quick Shapes.

## C++ additions and corrections

- `UiState`: persisted reduced motion/start-paused preferences, clipboard copy
  and preference reset; tests disable persistence.
- `ReviewRows`/`ReviewProxy`: bounded model adapters with case-insensitive search,
  sorting, count, row lookup, report/live deduplication and explicit review priority.
- `ScanController`: `ui`, `paused`, `elapsedSeconds`, `filesPerSecond`, `setPaused`;
  empty target URLs now clear the target instead of selecting `.`. Existing
  scan bindings remain available. Dark is the default for new workspaces.
- `FileScanWorker`: mutex/condition-variable pause at directory/read boundaries;
  cancellation wakes a paused worker. Elapsed time is wall time, while average
  processed files/second excludes requested pause time.
- `InvestigationController::setIgnored` returns success and emits a disposition
  signal, allowing truthful undo feedback and consistent live/report rows.
  Hash lookup normalizes case and clears stale results on a miss.
- `ResponseController`: exact vault-entry selection and operation completion
  signal. `deleteVaultCopy` verifies the selected record, restricted parent
  handles, object identity/type/streams/permissions and decrypted content before
  removal. A durable journal records the action; originals/restored files are
  never targeted. Recovery marks interrupted deletion for review.
- No schema migration: vault deletion uses the existing `permanent_delete`
  journal action and `deleted` vault state, with the exact vault entry in detail.

## Step 4 — responsive and accessibility checks

Window breakpoints: compact below 900, regular 900–1400, wide above 1400;
sidebar becomes an icon rail below 1000. Data tables also respond to available
width. Main content is centered and capped at 1400 logical pixels. The minimum
840 x 640 permits compact mode without forcing mobile-sized desktop controls.

Visible focus rings, accessible labels, plain-text artifact rendering, keyboard
sidebar/commands, Escape dismissal, hash copy feedback and confirmed irreversible
actions are included. New UI strings use `qsTr`; translation catalogs and a
full screen-reader user study are not part of this pass.

Contrast calculations: all 70 foreground/background pairs pass body AA at
4.5:1 or better; minimum 4.95:1. See [UI_CONTRAST.md](docs/UI_CONTRAST.md).
No trend data or scan completion percentage is invented. Only reversible ignore
decisions have direct Undo; quarantine offers a confirmed Restore shortcut.

## Build notes

The baseline and shared-foundation builds passed the existing tests. Rendering
the replacement screens caught and fixed a final-property conflict in `Panel`,
dialog sizing through the zero-sized host, and SVG subpath/scroll artifacts.
Qt 6.8's generated AOT C++ produced unreachable-template warnings with MSVC 18;
the build now uses Qt's documented `--only-bytecode` cache option. QML remains
precompiled to bytecode; compiler diagnostics are not suppressed. Scanner work
and model filtering remain in C++.

Final acceptance results and screenshots are recorded in `docs/UI_VERIFICATION.md`.

## Step 5 — distribution (Windows 10/11 installer)

- `installer/ZeroDayScanner.iss` + `scripts/installer.ps1`: single Inno Setup
  executable, per-user by default (no UAC), optional all-users install,
  Windows 10 1809+/11 x64 check, Start-menu and desktop shortcuts, upgrade in
  place, uninstall that keeps the workspace/quarantine vault. See
  [docs/INSTALLER.md](docs/INSTALLER.md).
- `scripts/package.ps1`: bundles app-local MSVC runtime DLLs instead of asking
  users to run `vc_redist`; fixed the mis-encoded dash in `START-HERE.txt`.
- `main.cpp`: opt-in `--software-renderer` (Qt Quick software scene graph) for
  machines without working Direct3D 11; exposed as a Start-menu shortcut.
- `zeroday.rc`: Windows version resource (product, file version, pre-release flag).
- Assumption: unsigned build. SmartScreen warnings are expected on other PCs
  until a code-signing certificate is supplied.
