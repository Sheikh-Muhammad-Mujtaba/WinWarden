-- System repairs (PLAN.md section 14, M23): the same maintenance_runs table, rebuilt so its result
-- kinds also allow the three repair outcomes, each worded only as the tool stated it:
-- repairs_reported (the tool said it repaired something), not_repaired (the tool said it could not
-- repair) and scheduled_at_restart (chkdsk said the volume will be checked at the next restart).
-- There is still no "fixed" or "healthy" kind. Existing rows are copied unchanged.
CREATE TABLE maintenance_runs_v11 (
    id TEXT PRIMARY KEY NOT NULL,
    command_id TEXT NOT NULL CHECK(length(command_id) BETWEEN 1 AND 64 AND command_id NOT GLOB '*[^a-z_]*'),
    drive TEXT CHECK(drive IS NULL OR (length(drive) = 1 AND drive GLOB '[A-Z]')),
    started_utc TEXT NOT NULL,
    finished_utc TEXT,
    state TEXT NOT NULL CHECK(state IN ('running','finished','cancelled','failed','interrupted')),
    exit_code INTEGER,
    outcome_kind TEXT CHECK(outcome_kind IS NULL OR outcome_kind IN
        ('no_problems_reported','problems_reported','inconclusive','failed','cancelled','not_started',
         'repairs_reported','not_repaired','scheduled_at_restart')),
    outcome TEXT NOT NULL DEFAULT '' CHECK(length(outcome) <= 1000),
    log_path TEXT CHECK(log_path IS NULL OR length(log_path) <= 1024)
);
-- statement-break
INSERT INTO maintenance_runs_v11(id,command_id,drive,started_utc,finished_utc,state,exit_code,outcome_kind,outcome,log_path)
    SELECT id,command_id,drive,started_utc,finished_utc,state,exit_code,outcome_kind,outcome,log_path FROM maintenance_runs;
-- statement-break
DROP TABLE maintenance_runs;
-- statement-break
ALTER TABLE maintenance_runs_v11 RENAME TO maintenance_runs;
-- statement-break
CREATE INDEX maintenance_runs_by_started ON maintenance_runs(started_utc);
