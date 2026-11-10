-- Scan schedules (PLAN.md section 13). A schedule only names a scan profile (the
-- profile ids are validated against read-only profiles in code); it never stores a
-- removal, quarantine or repair. Results hold counts and short messages, not paths.
CREATE TABLE schedules (
    id TEXT PRIMARY KEY NOT NULL,
    name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 60),
    profile_id TEXT NOT NULL CHECK(length(profile_id) BETWEEN 1 AND 80),
    target TEXT,
    cadence TEXT NOT NULL CHECK(cadence IN ('daily','weekly','interval')),
    weekdays INTEGER NOT NULL DEFAULT 127 CHECK(weekdays BETWEEN 0 AND 127),
    minute_of_day INTEGER NOT NULL DEFAULT 120 CHECK(minute_of_day BETWEEN 0 AND 1439),
    interval_minutes INTEGER NOT NULL DEFAULT 360 CHECK(interval_minutes BETWEEN 15 AND 10080),
    enabled INTEGER NOT NULL DEFAULT 1 CHECK(enabled IN (0,1)),
    only_when_idle INTEGER NOT NULL DEFAULT 0 CHECK(only_when_idle IN (0,1)),
    only_on_ac_power INTEGER NOT NULL DEFAULT 0 CHECK(only_on_ac_power IN (0,1)),
    skip_when_fullscreen INTEGER NOT NULL DEFAULT 1 CHECK(skip_when_fullscreen IN (0,1)),
    missed_policy TEXT NOT NULL DEFAULT 'run' CHECK(missed_policy IN ('run','skip')),
    created_utc TEXT NOT NULL,
    anchor_utc TEXT NOT NULL,
    last_run_utc TEXT,
    last_result TEXT NOT NULL DEFAULT '' CHECK(length(last_result) <= 500),
    last_result_utc TEXT,
    CHECK(cadence <> 'weekly' OR weekdays <> 0)
);
-- statement-break
CREATE INDEX schedules_by_created ON schedules(created_utc);
