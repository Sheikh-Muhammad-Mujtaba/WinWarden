-- System health runs (PLAN.md section 14, M22): one row per Windows health tool run started by an
-- explicit click. A row records which allow-listed command ran, on which drive letter (chkdsk only),
-- when, the tool's exit code, and the result worded as the tool stated it. The log file lives in the
-- app's own data folder; its path is sensitive and stays local. Rows are never needed to run anything.
CREATE TABLE maintenance_runs (
    id TEXT PRIMARY KEY NOT NULL,
    command_id TEXT NOT NULL CHECK(length(command_id) BETWEEN 1 AND 64 AND command_id NOT GLOB '*[^a-z_]*'),
    drive TEXT CHECK(drive IS NULL OR (length(drive) = 1 AND drive GLOB '[A-Z]')),
    started_utc TEXT NOT NULL,
    finished_utc TEXT,
    state TEXT NOT NULL CHECK(state IN ('running','finished','cancelled','failed','interrupted')),
    exit_code INTEGER,
    outcome_kind TEXT CHECK(outcome_kind IS NULL OR outcome_kind IN
        ('no_problems_reported','problems_reported','inconclusive','failed','cancelled','not_started')),
    outcome TEXT NOT NULL DEFAULT '' CHECK(length(outcome) <= 1000),
    log_path TEXT CHECK(log_path IS NULL OR length(log_path) <= 1024)
);
-- statement-break
CREATE INDEX maintenance_runs_by_started ON maintenance_runs(started_utc);
