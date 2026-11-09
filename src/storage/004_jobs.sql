-- Scan center: user-saved profiles and the persisted job queue.
-- Jobs only ever describe read-only checks; they never act on files.
CREATE TABLE scan_profiles (
    id TEXT PRIMARY KEY NOT NULL,
    name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 60),
    checks_json TEXT NOT NULL,
    target TEXT,
    created_utc TEXT NOT NULL
);
-- statement-break
CREATE TABLE jobs (
    id TEXT PRIMARY KEY NOT NULL,
    batch_id TEXT NOT NULL,
    profile_name TEXT NOT NULL,
    kind TEXT NOT NULL CHECK(kind IN ('registry','browser','host','filesystem','patterns','network')),
    target TEXT,
    state TEXT NOT NULL CHECK(state IN ('queued','running','completed','partial','failed','cancelled','skipped','interrupted')),
    message TEXT NOT NULL DEFAULT '',
    created_utc TEXT NOT NULL,
    started_utc TEXT,
    finished_utc TEXT,
    CHECK(kind NOT IN ('filesystem','patterns') OR target IS NOT NULL OR state='skipped')
);
-- statement-break
CREATE INDEX jobs_by_created ON jobs(created_utc);
