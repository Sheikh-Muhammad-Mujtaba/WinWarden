# Upstream port and extension matrix

Reference: https://github.com/interplains/zero-breach, version 0.1.8,
commit 1c7e9b6df81ea45982ec7d0f4fb607ffbbd55e00. Windows development build.
Re-checked 2026-12-11: upstream `main` is still at that commit (no newer release), and
its `iocs/adfection_iocs.txt` is byte-identical to the bundled feed (405 indicators).

Implemented means compiled functionality with the fixture checks listed below.
It does not mean the complete upstream Python suite has been ported or that
production detection, egress isolation and performance have been certified.

| Capability | Current implementation | Verification / remaining limits |
| --- | --- | --- |
| IOC parser and provenance | 405 bundled CC0 indicators; strict parser; boundary-aware domains/IPs; exact hashes | Malformed input, subdomain and lookalike fixtures pass. Feed is pinned, not automatically updated. |
| Browser SQLite | Chrome, Edge, Brave, Vivaldi, Chromium and Firefox history/cookie metadata/favicons | Synthetic SQLite, corruption, timestamps, host vs URL-reference grading. Cookie values/passwords are not selected. Live/legacy schema variants can produce gaps. |
| Locked browser databases (upstream `copy_locked`) | A database locked by an open browser is copied with its `-wal`/`-shm`/`-journal` into a private temporary folder (1 GiB cap, as upstream), read, then deleted and checked to be gone | Added 2026-12-11 after a real run failed on an open Chrome profile. Tested with an exclusive SQLite lock. A missing `-wal` copy is reported as partial; a file the browser holds exclusively (often Cookies) still fails with that reason. |
| Browser storage/cache | Bounded UTF-8/UTF-16 references; separate Firefox cache location | No successful contact inferred from arbitrary bytes. Structured cache-header and LevelDB decoding are incomplete. |
| Browser transport state | Exact Chromium HSTS fingerprints, Firefox HSTS, parsed Network Persistent State | Independent HSTS fixture, origin/path lookalikes and broken services. Broken alternative services are conservatively attempted, unlike upstream's contacted grade. |
| Hash evidence | Full-file SHA-256, published samples vs legitimate vulnerable-driver roles | Empty/Unicode/multichunk/locked files, hard-link deduplication, recurrence, cancellation. History alone does not raise verdict. |
| Windows registry | HKCU COM in both views; HKCU/HKLM Run/RunOnce; bounded target hashing and offline WinTrust status | Disposable HKCU fixture and local-file probe. Offline trust status is metadata, never a finding by itself. Broader COM heuristics and signer certificate details remain limited. No registry modification. |
| DNS | Passive cache plus retained DNS Client Operational events | Synthetic cache/XML, malformed data, logging/retention limits. Protective sink mappings are excluded. Real channel retrieval is compiled but not acceptance-tested on personal event logs. |
| Hosts / known path | Local hosts mappings and System32/drivers/HW.sys probe | Protective hosts blocks excluded; synthetic vulnerable-driver distinction and file-action linkage pass. No name-only malware classification. |
| Optional Candiru patterns | Native pinned YARA-X 1.21.0, two unchanged research rules, includes disabled | Inert fixtures for both rules, negative/threshold controls, limits, cancellation and persisted file evidence. Not a sensitivity benchmark. Separate licenses retained. |
| Evidence/report persistence | Schema 2, transactional reports/coverage, JSON summary export, history | Migration preservation, future-version refusal, interrupted scans, failed-commit rollback and network/file links tested. Exports summarize filesystem results; full inventory stays in SQLite. |
| No intentional external contact | Local matching, passive tables, offline geolocation/trust | No indicator resolution/probes/uploads. Path checks are not a process sandbox; independent egress monitoring remains open. |
| Full persistence sweep | Not provided | Upstream's --deep sweep is itself unimplemented; not an existing parity feature. |
| Hash-scan scope (upstream default roots) | Upstream hashes AppData, LocalAppData, ProgramData, Temp, Windows\Temp, Downloads, Desktop, Documents and Users\Public by default | WinWarden's file-system scan hashes the folder or drive the user chooses; Deep scan covers every fixed drive. There is no one-click preset for exactly upstream's root list. |
| `--quick` (skip hashing) / `--json` report / `--iocs` custom feed | Quick scan profile (registry, browsers, host; no hashing); JSON summary and HTML report export | The indicator feed is pinned in the app: there is no option to load a different indicator file (upstream `--iocs`) or fetch an updated feed (upstream `update-iocs.py`). |
| Blocklist exports (upstream `dist/`) | Not provided | Upstream publishes hosts/adblock/dnsmasq/MISP/STIX files built from the feed; these are distribution artifacts, not scanner checks. |
| Egress guard (upstream `netguard`) | Not provided as a runtime guard | Upstream blocks network calls inside its own process. WinWarden makes no intentional external contact, but nothing in-process prevents it; independent egress monitoring remains open. |

## Extensions beyond upstream

| Capability | Current implementation | Remaining qualification |
| --- | --- | --- |
| Drives and inventory | Automatic local volume metadata refresh; explicit whole-drive/folder selection; extension/progress counters | Very large/slow/removable media and long-running memory/performance qualification. No scan starts on discovery. |
| File response | Explicit hash/identity confirmation, DPAPI quarantine, restore to new path, permanent entry deletion, reversible finding ignore | Synthetic safety/recovery fixtures pass. Independent security review, physical full-disk/power-loss testing, expiry/content-wide ignore UI and vault removal workflow remain open. |
| Network | Native TCP/UDP IPv4/IPv6 owner-PID snapshots, process correlation, IOC findings, observed communication paths | Synthetic evidence fixtures plus a controlled native loopback TCP listener/connection and UDP IPv4/IPv6 test. PID churn/restricted-provider qualification remains open. Snapshots miss short-lived activity. No packet capture or HTTPS request/payload visibility. |
| Offline map | Natural Earth outlines; user-imported IP-prefix locations; longest-prefix lookup | Private/reserved/unknown addresses unplaced, invalid coordinates rejected. No bundled endpoint geolocation or online lookup. |
| GUI and packaging | Original artwork, responsive QML, light/dark modes, drive/collector/action/history controls, reproducible Windows folder/ZIP | Rendered resize/high-DPI tests. Full assistive-technology audit, clean Windows VM, signing/public-release licensing review remain separate gates. |
| Other platforms | Portable domain/core; some Linux source adapters | Linux GUI/collector acceptance and Android APK/AAB are not delivered. Android cannot access desktop-equivalent private data. |

The reference checkout is in the sibling maintenance directory, not a runtime
dependency. Tests do not read personal browser profiles or execute malware.
The native socket fixture briefly reads OS tables in memory and asserts only its
own loopback sockets; unrelated observations are not logged or persisted.
See VERIFICATION.md, RESPONSE_SECURITY.md and PATTERN_SCANNING.md.
