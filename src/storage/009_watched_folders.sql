-- Watched folders (PLAN.md section 13): user-chosen local folders whose new and changed files are
-- checked read-only. A row only names a folder and whether watching is on; nothing here can start an
-- action on a file. New folders start switched off. The path is sensitive and stays local.
CREATE TABLE watched_folders (
    id TEXT PRIMARY KEY NOT NULL,
    path TEXT NOT NULL UNIQUE CHECK(length(path) BETWEEN 3 AND 1024),
    enabled INTEGER NOT NULL DEFAULT 0 CHECK(enabled IN (0,1)),
    created_utc TEXT NOT NULL,
    last_event_utc TEXT
);
-- statement-break
CREATE INDEX watched_folders_by_created ON watched_folders(created_utc);
