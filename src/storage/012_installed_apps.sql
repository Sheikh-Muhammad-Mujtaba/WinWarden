-- Installed-app history (PLAN.md section 16, leftover detection). Each leftover scan records the
-- names in the Windows uninstall list. A name seen here earlier that is no longer installed is
-- "seen installed earlier": high-confidence evidence that a folder or key with that name is a
-- leftover. Only display names, publishers and dates are kept; no paths. Users can clear it.
CREATE TABLE installed_apps_seen (
    name_key TEXT PRIMARY KEY NOT NULL CHECK(length(name_key) BETWEEN 1 AND 256),
    name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 512),
    publisher TEXT NOT NULL DEFAULT '' CHECK(length(publisher) <= 512),
    first_seen_utc TEXT NOT NULL,
    last_seen_utc TEXT NOT NULL,
    installed INTEGER NOT NULL DEFAULT 1 CHECK(installed IN (0, 1)),
    gone_since_utc TEXT,
    CHECK((installed = 1 AND gone_since_utc IS NULL) OR (installed = 0 AND gone_since_utc IS NOT NULL))
);
-- statement-break
CREATE INDEX installed_apps_seen_gone ON installed_apps_seen(installed, gone_since_utc);
