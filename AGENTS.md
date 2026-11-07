# Project instructions

## Scope and current stage

Build ZeroDay Scanner as a Windows-first C++20 / Qt 6 Quick / QML application.
Linux and Android are planned targets with explicit capability differences.
The current milestone is Windows feature implementation and acceptance testing,
not a production-certified scanner.
Read PLAN.md and README.md before extending the application. Update their
implementation status when behavior changes. Do not call scaffolding complete
feature parity, or describe unbuilt UI as tested.

## Architecture

- `src/core`: portable C++ domain types and policy; no Qt, UI, OS mutations, or network.
- `src/app`: Qt entry point, application state, persistence wiring.
- `src/storage`: SQLite migrations. Use prepared queries and explicit migrations.
- `src/platform`: bounded collectors and platform capability adapters.
- `src/response`: explicit Windows quarantine/restore/delete services.
- `qml`: presentation only; never scan, hash, query large datasets, or delete files here.
- `tests`: synthetic fixtures and unit/integration tests. Never use actual malware.
- `docs`: architecture, upstream parity, data handling, and verification records.

Use bounded background workers, cancellation, backpressure, and batched model
updates for scans. Give each SQLite connection a clear owner thread. Keep the
main UI thread responsive. Use RAII, standard containers, strong types, and
compiler warnings. Do not implement cryptographic primitives from scratch.

## Evidence and privacy

- Match published indicators without resolving, pinging, or contacting them.
- Do not upload files, hashes, network endpoints, or reports by default.
- Preserve evidence grades, indicator provenance, uncertainty, and coverage gaps.
- Unreadable, unsupported, cancelled, and skipped checks are not clean checks.
- A SHA-256 identifies file content, not maliciousness. A historical match is
  "seen before" unless separately supported by a still-applicable verdict.
- Finding IDs/evidence digests are distinct from a file's SHA-256.
- Ignore is a scoped, reversible user disposition, not a benign verdict.
- An open port, foreign IP, unsigned file, extension, or connection alone is
  not a malicious finding. Show rule and evidence for every classification.
- Do not decrypt passwords/cookie values or retain request bodies/auth headers.
- Stored paths, domain names, process details, and reports are sensitive. Keep
  them local; provide retention controls. Never label plain SQLite encrypted.

## File actions

Scanning and network collection are read-only. App-owned database/log writes are
separate. Only the explicit response service may change user-selected files.
Do not implement automatic deletion, bulk permanent deletion, or silent elevation.
Every quarantine/delete request must originate from the user, name the exact
file, and revalidate identity, content hash, and eligibility immediately before
acting. Use handle-based OS APIs; reject changed files, reparse points/symlinks,
remote paths, unexpected hard links, and protected system/application locations.

Quarantine requires restricted storage, non-executable opaque entries, durable
metadata, verified copied content, a crash-recoverable action journal, and tested
restore. Never delete the original until the quarantine copy and journal are
durably verified. Restore must not overwrite an existing path. Permanent delete
requires a separate explicit confirmation and is not a secure-erasure promise.
Disable these actions until their acceptance tests pass; do not wire placeholder
buttons to real filesystem operations. Refusal/failure must leave a truthful log.

## Network views

Use local OS connection/listener inventories initially; no active port scans.
Keep observed connections separate from IOC/rule findings. Show process/PID,
protocol, endpoints, state, timestamps, and visibility limits. A socket table
does not reveal HTTPS URLs or request bodies. Optional capture needs a separate
user-started session, documented privileges, retention, and installed dependency.
Do not install a packet driver, intercept TLS, or enable capture automatically.
Geolocation is optional, approximate, and based on user-supplied offline data.
Local/private/reserved IPs and unknown locations must not get invented coordinates.

## UI and feature truthfulness

Use accessible Qt Quick Controls, keyboard focus, readable contrast, text labels
alongside severity colors, scalable layouts, and reduced-motion support.
Use empty states until real data exists. Do not fabricate scans, counts, threats,
network activity, or map positions. Clearly label planned and unsupported features.

## Validation and delivery

- Windows portable core: `./scripts/build.ps1 -Preset core-debug`.
- Qt desktop: `./scripts/build.ps1 -Preset desktop-release -QtRoot <kit-path>`.
- Schema: `python tests/test_schema.py` with Python 3 (SQLite standard library).
- Add tests for evidence classification, scan count integrity, hash-history
  transitions, path/identity checks, migrations, journal recovery, and cancellation.
- Scan only synthetic directories in tests; do not scan the developer's profiles
  or manipulate real findings as a test.
- Qt 6.8.3 MSVC x64 is installed. Record compilation/rendering and collector
  acceptance separately; the portable core must still build without Qt.
- Preserve upstream Apache-2.0 notices for copied/adapted code, CC0 indicator
  provenance, and the separate licenses for optional rules. Select Qt modules
  deliberately; document distribution obligations before packaging.
- Do not install large SDKs, publish artifacts, or claim signing without doing
  and recording the corresponding work. Initialization does not include SDK setup.

Use a single agent unless the user explicitly requests delegation.
