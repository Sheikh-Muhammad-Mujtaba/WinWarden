# Optional research patterns

Choose a local folder or drive, then use **Research patterns** in Indicator
checks. This is a separate user-started read-only check. It does not run on
startup or during an ordinary inventory unless explicitly selected.

The Windows build uses YARA-X 1.21.0 through its native C API. The two unchanged
Candiru research rules from the pinned reference commit are compiled from Qt
resources with includes disabled. No external rules, downloads, samples, process
memory, or target execution are involved. Matches are **file-pattern / needs
review**, retaining rule ID, author, source, license, full SHA-256 and file identity.
The app does not interpret a pattern match as exact sample identity or infection.

Limits: 1 MiB per file, 256 MiB per session, 50,000 candidate files, 100,000
directory entries, 20,000 visited/pending directories, depth 64, 10,000 findings,
and a five-minute session budget. The engine timeout is five seconds per file;
YARA-X documents that it is best effort. Cancellation is checked between reads
and engine calls. Cache/dependency/system servicing directories, reparse/cloud
paths and application database/vault contents are excluded. Every limit/skip
causes partial coverage; up to 500 individual gap reasons are retained with the
complete gap count. No archive unpacking occurs. Rules' own size/PE conditions
can make a complete check produce no match.

The same verified bytes supply both the rule engine and SHA-256. Findings are
persisted as local-file evidence, so explicit response still rechecks identity
and current content through the response service. All ordinary safety gates apply.

Install the optional build dependency with scripts/install-pattern-engine.ps1,
then rebuild. Without the kit, core/desktop builds remain possible and the GUI
disables pattern checks. The 19 MB download expands to approximately 81 MiB of
development files; the deployed runtime DLL adds approximately 21 MiB.

Synthetic tests cover the pinned rule threshold, a non-matching control, byte
limits, pruned directories, cancellation and report persistence. They do not
measure real-world detection sensitivity, prove absence of malware, or provide
parser isolation against hostile files.
