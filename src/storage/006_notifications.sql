-- In-app notification center (PLAN.md §13). Titles and bodies hold counts and
-- short descriptions only; file paths are never written here.
CREATE TABLE notifications (
    id TEXT PRIMARY KEY NOT NULL,
    created_utc TEXT NOT NULL,
    kind TEXT NOT NULL CHECK(kind IN ('scan_finished','findings','known_malicious','check_failed','action_finished')),
    severity TEXT NOT NULL CHECK(severity IN ('info','warning','high')),
    title TEXT NOT NULL CHECK(length(title) BETWEEN 1 AND 120),
    body TEXT NOT NULL DEFAULT '' CHECK(length(body) <= 500),
    link TEXT,
    read_utc TEXT
);
-- statement-break
CREATE INDEX notifications_by_created ON notifications(created_utc);
