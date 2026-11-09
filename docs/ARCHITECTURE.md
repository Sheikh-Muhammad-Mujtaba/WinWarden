# Architecture

## Data flow

QML views -> application commands -> bounded scan/observation workers -> typed
evidence and progress -> a database writer and Qt item models -> views/reports.
The response service is a separate path reached only by explicit user commands.
It does not execute as a scan-module side effect.

The current source includes core domain primitives, SQLite bootstrap/schema, a QML
shell, and a read-only folder inventory worker. IOC collectors, response, network,
and graph services below are planned.

## Component boundaries

| Component | Responsibility | Must not do |
| --- | --- | --- |
| Core | Evidence, provenance, counts, action request policy | OS mutation, network, UI |
| Scanner | User-selected inventory, hashing and artifact checks | Start unsolicited scans, remediation |
| Collectors | Read local OS/browser/file metadata through platform adapters | Escalate, contact an IOC |
| Storage | Versioned SQLite, history, prepared queries, action journal | Treat a hash as a verdict |
| Response | Confirmed file quarantine/restore/delete with handle validation | Trust a stale path, auto-delete |
| Network | Passive observations, process identity, evidence-backed rules | Active port scanning or TLS interception |
| QML/models | Responsive interaction and honest capability/progress display | Heavy file reads or large SQL queries |
| Reports | Core HTML writer from fixed templates; app worker gathers scan, system and journal data | Scripts, external links or fonts, unescaped values, uploads |

## Identity and evidence

File content identity is a canonical SHA-256 of complete bytes. An observation
records path, stable OS identity, scan, time, and hashing outcome. Multiple paths
can have the same bytes. A changed file gets a new observation, not a rewritten past.
Non-file findings receive evidence digests over a versioned canonical record; the
canonicalization contract must be implemented before using those digests for dedup.
Rule/source/version and evidence grades travel with each finding. Dispositions and
ignore scopes are separate records. Current rules are evaluated again on each scan.

Core statistics count terminal outcomes by extension; the scan worker must own
root/file-identity deduplication. Extension statistics do not validate file format.
Discovery errors, partial file reads, unsupported modules and interrupted workers
must be represented in coverage as well as in visible progress.

## Persistence and concurrency

SQLite foreign keys are enabled on each connection. Schema version uses user_version;
each migration is transactional and a newer unknown version is refused. Use prepared
parameters for data. The bootstrap connection stays on the main thread; worker
connections must be created and used in their owner threads. A serialized writer
will publish progress/model snapshots in bounded batches. Raw multi-gigabyte file
contents are never database fields.

The initial bootstrap writes only the app-owned DB. `ScanController` starts a
worker object on a `QThread`; that worker opens its own named SQLite connection,
streams file hashes in chunks, emits model updates for QML, and writes scan/file
observation rows. It does not yet implement encryption, hardened data-directory
ownership checks, journal recovery, retention, or asynchronous large history
queries. These must be addressed before sensitive collection and file actions are
enabled. Sensitive data is never committed to the repository.

## Response boundary

The core action gate is illustrative policy, not a filesystem security check.
Concrete providers must hold and validate OS file handles/identity, protect the vault,
coordinate durable DB/filesystem operations, and record auditable failures. Use a
two-phase workflow designed for the fact that SQLite and the filesystem cannot share
one transaction. No UI caller can pass a boolean that bypasses the provider's checks.
Quarantine blobs must not be exposed as executable originals. Restore does not launch
the content. No response service is implemented in this milestone.

## Network and map

Separate observation sessions from scans. Endpoint snapshots are not packet capture
or complete history. Enrich process identity with creation time to handle PID reuse.
Local/private/reserved/unmapped addresses never receive fabricated geographic data.
A map database must carry its license, version and accuracy note. All enrichment is
offline by default. Network observations link to findings only through explicit
rules; a connection does not become a finding simply because it exists.

## Platform capability contract

Report one of available, unsupported, missing_dependency, permission_denied, or
not_implemented per provider. A capability is not successful scan coverage. Windows
host collectors do not silently run on Linux/Android. The Android version will
primarily support explicit imports and permitted data, not other apps' databases.

## UI direction

Quiet investigation workspace: dark ink sidebar, warm neutral surfaces, restrained
green accents, dense readable records, text evidence labels, and explicit empty
states. Qt Quick Controls provide native keyboard/focus semantics. Use system fonts
for readable Windows scaling and avoid a runtime font download. Compact widths use
an accessible page selector; large screens use persistent navigation. No automatic
animations or simulated live data. Full keyboard/screen-reader/contrast verification
is a release gate, not a claim attached to the unbuilt source shell.

QML can ask the controller to choose a folder, start or cancel a read-only inventory,
and display exposed item models. It has no direct filesystem, network, database, or
file response authority.
