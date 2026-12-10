"""Schema invariants using in-memory synthetic data; no user files or profiles."""
from pathlib import Path
import sqlite3
import unittest

SCHEMA = Path(__file__).resolve().parents[1] / "src/storage/001_initial.sql"
REPORTS = SCHEMA.with_name("002_reports.sql")
TRUST = SCHEMA.with_name("003_trust.sql")
JOBS = SCHEMA.with_name("004_jobs.sql")
CACHE = SCHEMA.with_name("005_hash_cache.sql")
NOTICES = SCHEMA.with_name("006_notifications.sql")
CLEANUP = SCHEMA.with_name("007_cleanup_journal.sql")
SCHEDULES = SCHEMA.with_name("008_schedules.sql")
WATCHED = SCHEMA.with_name("009_watched_folders.sql")
MAINTENANCE = SCHEMA.with_name("010_maintenance_runs.sql")
REPAIRS = SCHEMA.with_name("011_maintenance_repairs.sql")
INSTALLED = SCHEMA.with_name("012_installed_apps.sql")
DIGEST = "a" * 64
NOW = "2026-11-07T00:00:00Z"


class SchemaTests(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.db.execute("PRAGMA foreign_keys=ON")
        self.db.execute("BEGIN")
        for statement in SCHEMA.read_text(encoding="utf-8").split("-- statement-break"):
            self.db.execute(statement)
        for migration in (REPORTS, TRUST, JOBS, CACHE, NOTICES, CLEANUP, SCHEDULES, WATCHED, MAINTENANCE, REPAIRS, INSTALLED):
            for statement in migration.read_text(encoding="utf-8").split("-- statement-break"):
                self.db.execute(statement)
        self.db.execute("PRAGMA user_version=12")
        self.db.commit()
        self.db.execute("INSERT INTO scans(id, started_utc, platform, mode, state) VALUES(?,?,?,?,?)",
                        ("scan-1", NOW, "fixture", "custom", "running"))

    def tearDown(self):
        self.db.close()

    def add_content(self):
        self.db.execute("INSERT INTO file_contents VALUES(?,?,?,?)", (DIGEST, 12, NOW, NOW))

    def add_observation(self, identifier="file-1", identity="volume:file-1"):
        self.db.execute("INSERT INTO file_observations VALUES(?,?,?,?,?,?,?,?,?,?)",
                        (identifier, "scan-1", identity, "fixture.exe", ".exe", DIGEST,
                         "complete", "completed", NOW, None))

    def add_finding(self):
        self.db.execute("""INSERT INTO findings
            (id,scan_id,file_observation_id,artifact_kind,evidence_digest,evidence_grade,
             verdict,source,rule_id,rule_version,observed_utc,explanation)
            VALUES(?,?,?,?,?,?,?,?,?,?,?,?)""",
            ("finding-1", "scan-1", "file-1", "local_file", "b" * 64, "file-pattern",
             "needs_review", "fixture", "fixture-rule", "1", NOW, "Synthetic match"))

    def test_migration_version_and_integrity(self):
        self.assertEqual(self.db.execute("PRAGMA user_version").fetchone()[0], 12)
        self.assertEqual(self.db.execute("PRAGMA integrity_check").fetchone()[0], "ok")

    def test_partial_hash_is_rejected(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO file_contents VALUES(?,?,?,?)", ("abc", 1, NOW, NOW))

    def test_report_must_link_to_an_existing_scan(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO investigation_reports VALUES(?,?)", ("missing", "{}"))
        self.db.execute("INSERT INTO investigation_reports VALUES(?,?)", ("scan-1", '{"module":"fixture"}'))
        self.assertEqual(self.db.execute("SELECT count(*) FROM investigation_reports").fetchone()[0], 1)

    def test_complete_hash_cannot_reference_missing_content(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_observation()

    def test_same_content_can_have_multiple_paths_but_identity_is_not_double_counted(self):
        self.add_content()
        self.add_observation()
        self.add_observation("file-2", "volume:file-2")
        self.assertEqual(self.db.execute("SELECT count(*) FROM file_observations WHERE sha256=?",
                                        (DIGEST,)).fetchone()[0], 2)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_observation("file-3", "volume:file-1")

    def test_same_hash_can_be_seen_again_in_a_later_scan(self):
        self.add_content()
        self.add_observation()
        self.db.execute("INSERT INTO scans(id, started_utc, platform, mode, state) VALUES(?,?,?,?,?)",
                        ("scan-2", NOW, "fixture", "custom", "running"))
        self.db.execute("INSERT INTO file_observations VALUES(?,?,?,?,?,?,?,?,?,?)",
                        ("file-2", "scan-2", "volume:file-1", "fixture.exe", ".exe", DIGEST,
                         "complete", "completed", NOW, None))
        scans = {row[0] for row in self.db.execute(
            "SELECT scan_id FROM file_observations WHERE sha256=?", (DIGEST,))}
        self.assertEqual(scans, {"scan-1", "scan-2"})

    def test_extension_statistics_match_scan_rows(self):
        self.add_content()
        self.add_observation()
        self.db.execute("""INSERT INTO extension_statistics
            (scan_id, extension, discovered, completed, skipped, failed, hashed, bytes_read)
            VALUES(?,?,?,?,?,?,?,?)""",
            ("scan-1", ".exe", 1, 1, 0, 0, 1, 12))
        self.assertEqual(self.db.execute(
            "SELECT hashed, bytes_read FROM extension_statistics WHERE scan_id='scan-1' AND extension='.exe'"
        ).fetchone(), (1, 12))

    def test_failed_hash_has_no_digest(self):
        self.add_content()
        self.add_observation()
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE file_observations SET hash_state='failed' WHERE id='file-1'")

    def test_finding_cannot_link_to_a_file_from_another_scan(self):
        self.add_content()
        self.add_observation()
        self.add_finding()
        self.db.execute("INSERT INTO scans(id, started_utc, platform, mode, state) VALUES(?,?,?,?,?)",
                        ("scan-2", NOW, "fixture", "custom", "running"))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE findings SET scan_id='scan-2' WHERE id='finding-1'")

    def test_statistics_cannot_claim_more_completed_than_discovered(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO extension_statistics(scan_id,extension,discovered,completed) VALUES(?,?,?,?)",
                            ("scan-1", ".xls", 1, 2))

    def test_ignore_is_separate_from_verdict(self):
        self.add_content()
        self.add_observation()
        self.add_finding()
        self.db.execute("INSERT INTO ignore_rules(id,scope,finding_id,created_utc,reason) VALUES(?,?,?,?,?)",
                        ("ignore-1", "finding", "finding-1", NOW, "User review pending"))
        self.assertEqual(self.db.execute("SELECT verdict FROM findings").fetchone()[0], "needs_review")
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO ignore_rules(id,scope,sha256,created_utc,reason) VALUES(?,?,?,?,?)",
                            ("ignore-2", "content_rule", DIGEST, NOW, "Missing rule scope"))

    def test_file_response_requires_expected_identity_and_hash(self):
        self.add_content()
        self.add_observation()
        self.add_finding()
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("""INSERT INTO action_journal
                (id,finding_id,action,state,requested_utc,updated_utc,confirmed_utc)
                VALUES(?,?,?,?,?,?,?)""",
                ("action-1", "finding-1", "permanent_delete", "prepared", NOW, NOW, NOW))

    def trust(self, identifier, sha256=DIGEST, note="", created=NOW, revoked=None):
        self.db.execute("INSERT INTO trusted_content(id,sha256,created_utc,revoked_utc,note) VALUES(?,?,?,?,?)",
                        (identifier, sha256, created, revoked, note))

    def test_trust_allows_one_active_entry_per_content(self):
        self.trust("trust-1")
        with self.assertRaises(sqlite3.IntegrityError):
            self.trust("trust-2")
        self.db.execute("UPDATE trusted_content SET revoked_utc=? WHERE id='trust-1'", ("2026-11-08T00:00:00Z",))
        self.trust("trust-3", created="2026-11-09T00:00:00Z")
        active = self.db.execute("SELECT id FROM trusted_content WHERE revoked_utc IS NULL").fetchall()
        self.assertEqual(active, [("trust-3",)])

    def test_trust_rejects_partial_hash_long_note_and_reversed_times(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.trust("bad-hash", sha256="ABC")
        with self.assertRaises(sqlite3.IntegrityError):
            self.trust("bad-note", note="x" * 501)
        with self.assertRaises(sqlite3.IntegrityError):
            self.trust("bad-time", revoked="2000-01-01T00:00:00Z")

    def test_trust_does_not_change_finding_verdict(self):
        self.add_content()
        self.add_observation()
        self.add_finding()
        self.trust("trust-1", note="Checked by user")
        self.assertEqual(self.db.execute("SELECT verdict FROM findings").fetchone()[0], "needs_review")

    def add_job(self, identifier, kind="registry", target=None, state="queued"):
        self.db.execute("INSERT INTO jobs(id,batch_id,profile_name,kind,target,state,created_utc) VALUES(?,?,?,?,?,?,?)",
                        (identifier, "batch-1", "Quick scan", kind, target, state, NOW))

    def test_jobs_only_allow_read_only_check_kinds(self):
        self.add_job("job-1")
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_job("job-2", kind="permanent_delete")
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_job("job-3", state="done")

    def test_target_checks_need_a_target_unless_skipped(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_job("job-1", kind="filesystem")
        self.add_job("job-2", kind="filesystem", state="skipped")
        self.add_job("job-3", kind="filesystem", target="C:/")
        self.assertEqual(self.db.execute("SELECT count(*) FROM jobs").fetchone()[0], 2)

    def test_profile_name_is_bounded(self):
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO scan_profiles VALUES(?,?,?,?,?)", ("p1", "   ", "[]", None, NOW))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO scan_profiles VALUES(?,?,?,?,?)", ("p2", "n" * 61, "[]", None, NOW))
        self.db.execute("INSERT INTO scan_profiles VALUES(?,?,?,?,?)", ("p3", "Weekly", '["registry"]', None, NOW))

    def test_hash_cache_holds_identities_not_paths_or_verdicts(self):
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(hash_cache)")}
        self.assertNotIn("path", columns)
        self.assertNotIn("verdict", columns)
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO hash_cache VALUES(?,?,?,?,?,?)", ("win:1:2:3", -1, 0, 0, DIGEST, NOW))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO hash_cache VALUES(?,?,?,?,?,?)", ("win:1:2:3", 1, 0, 0, "abc", NOW))
        self.db.execute("INSERT INTO hash_cache VALUES(?,?,?,?,?,?)", ("win:1:2:3", 1, 0, 0, DIGEST, NOW))

    def test_notifications_accept_known_kinds_and_bounded_text(self):
        def add(identifier, kind="findings", severity="warning", title="Items need review", body=""):
            self.db.execute("INSERT INTO notifications(id,created_utc,kind,severity,title,body) VALUES(?,?,?,?,?,?)",
                            (identifier, NOW, kind, severity, title, body))
        add("n1")
        for bad in ({"kind": "delete_file"}, {"severity": "critical"}, {"title": ""}, {"title": "t" * 121}, {"body": "b" * 501}):
            with self.assertRaises(sqlite3.IntegrityError):
                add("n-bad", **bad)
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(notifications)")}
        self.assertNotIn("path", columns)

    def add_batch(self, identifier="batch-1", source="duplicates", mode="recycle_bin"):
        self.db.execute("INSERT INTO cleanup_batches(id,source,mode,item_count,total_bytes,state,confirmed_utc) VALUES(?,?,?,?,?,?,?)",
                        (identifier, source, mode, 1, 10, "running", NOW))

    def add_action(self, identifier, kind="file", action="permanent_delete", state="pending", backup=None, digest=None,
                   position=0, batch="batch-1"):
        self.db.execute("""INSERT INTO cleanup_actions(id,batch_id,position,target_kind,action,target,state,
            backup_path,backup_sha256,expected_sha256,updated_utc) VALUES(?,?,?,?,?,?,?,?,?,?,?)""",
            (identifier, batch, position, kind, action, "C:/fixture/item", state, backup,
             DIGEST if backup else None, digest, NOW))

    def test_cleanup_journal_accepts_only_known_sources_modes_and_states(self):
        self.add_batch()
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_batch("batch-2", source="scheduled_cleanup")
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_batch("batch-3", mode="secure_erase")
        self.add_action("a1")
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("a2", state="done", position=1)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("a3", action="shred", position=2)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("a4", position=0)  # one row per listed position
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("a5", batch="missing", position=3)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("a6", digest="ABC", position=4)

    def test_registry_key_is_never_touched_without_a_verified_backup(self):
        self.add_batch(source="leftover_registry")
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("r1", kind="file", action="registry_delete")
        self.add_action("r2", kind="registry_key", action="registry_delete", state="skipped", position=1)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_action("r3", kind="registry_key", action="registry_delete", state="started", position=2)
        self.add_action("r4", kind="registry_key", action="registry_delete", state="started", backup="C:/vault/r4.json", position=3)
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE cleanup_actions SET backup_sha256=NULL WHERE id='r4'")

    def add_schedule(self, sid="sch-1", **over):
        row = dict(id=sid, name="Nightly quick scan", profile_id="quick", target=None, cadence="daily", weekdays=127,
                   minute_of_day=120, interval_minutes=360, enabled=1, only_when_idle=0, only_on_ac_power=0,
                   skip_when_fullscreen=1, missed_policy="run", created_utc=NOW, anchor_utc=NOW)
        row.update(over)
        self.db.execute("INSERT INTO schedules(%s) VALUES(%s)" % (",".join(row), ",".join("?" * len(row))), tuple(row.values()))

    def test_schedules_accept_only_known_cadences_and_bounded_values(self):
        self.add_schedule()
        self.add_schedule("sch-2", cadence="weekly", weekdays=5, name="Weekdays")
        self.add_schedule("sch-3", cadence="interval", interval_minutes=15)
        for bad in (dict(cadence="monthly"), dict(cadence="weekly", weekdays=0), dict(weekdays=128), dict(minute_of_day=1440),
                    dict(interval_minutes=14), dict(interval_minutes=10081), dict(enabled=2), dict(missed_policy="later"),
                    dict(name="   "), dict(name="x" * 61), dict(profile_id=""), dict(last_result="x" * 501)):
            with self.subTest(bad=bad), self.assertRaises(sqlite3.IntegrityError):
                self.add_schedule("sch-bad", **bad)
        with self.assertRaises(sqlite3.IntegrityError):
            self.add_schedule("sch-1")  # ids are unique

    def test_watched_folders_start_off_and_are_unique(self):
        self.db.execute("INSERT INTO watched_folders(id,path,created_utc) VALUES('w1','C:/Users/x/Downloads',?)", (NOW,))
        self.assertEqual(self.db.execute("SELECT enabled FROM watched_folders WHERE id='w1'").fetchone()[0], 0)
        for row in (("w2", "C:/Users/x/Downloads", 0), ("w3", "C:/y", 2), ("w4", "C", 0), ("w5", "C:/" + "x" * 1030, 0)):
            with self.subTest(row=row), self.assertRaises(sqlite3.IntegrityError):
                self.db.execute("INSERT INTO watched_folders(id,path,enabled,created_utc) VALUES(?,?,?,?)", row + (NOW,))

    def test_maintenance_runs_accept_only_bounded_values(self):
        insert = "INSERT INTO maintenance_runs(id,command_id,drive,started_utc,state,outcome_kind,outcome) VALUES(?,?,?,?,?,?,?)"
        self.db.execute(insert, ("m1", "chkdsk_read_only", "C", NOW, "finished", "no_problems_reported", "ok"))
        self.db.execute(insert, ("m2", "sfc_verify_only", None, NOW, "running", None, ""))
        self.db.execute(insert, ("m3", "dism_scan_health", None, NOW, "cancelled", "cancelled", ""))
        bad_rows = (
            ("m4", "chkdsk_read_only", "C:", NOW, "running", None, ""),        # not one letter
            ("m5", "chkdsk_read_only", "c", NOW, "running", None, ""),         # lower case
            ("m6", "chkdsk_read_only", "1", NOW, "running", None, ""),         # not a letter
            ("m7", "x; DROP TABLE y", None, NOW, "running", None, ""),         # odd command id
            ("m8", "", None, NOW, "running", None, ""),                        # empty command id
            ("m9", "sfc_verify_only", None, NOW, "done", None, ""),            # unknown state
            ("m10", "sfc_verify_only", None, NOW, "finished", "fixed", ""),    # unknown outcome kind
            ("m11", "sfc_verify_only", None, NOW, "finished", None, "x" * 1001),
            ("m1", "sfc_verify_only", None, NOW, "running", None, ""),         # ids are unique
        )
        for row in bad_rows:
            with self.subTest(row=row), self.assertRaises(sqlite3.IntegrityError):
                self.db.execute(insert, row)

    def test_repair_outcomes_and_rebuild_keeps_rows(self):
        insert = "INSERT INTO maintenance_runs(id,command_id,drive,started_utc,state,outcome_kind,outcome) VALUES(?,?,?,?,?,?,?)"
        for index, kind in enumerate(("repairs_reported", "not_repaired", "scheduled_at_restart")):
            self.db.execute(insert, (f"r{index}", "chkdsk_fix", "C", NOW, "finished", kind, "as the tool said"))
        for kind in ("fixed", "healthy", "repaired"):
            with self.subTest(kind=kind), self.assertRaises(sqlite3.IntegrityError):
                self.db.execute(insert, ("bad-" + kind, "sfc_scan_now", None, NOW, "finished", kind, ""))
        # A version 10 database keeps its rows when 011 rebuilds the table.
        old = sqlite3.connect(":memory:")
        for migration in (SCHEMA, REPORTS, TRUST, JOBS, CACHE, NOTICES, CLEANUP, SCHEDULES, WATCHED, MAINTENANCE):
            for statement in migration.read_text(encoding="utf-8").split("-- statement-break"):
                old.execute(statement)
        old.execute(insert, ("kept", "chkdsk_read_only", "D", NOW, "finished", "problems_reported", "kept text"))
        for statement in REPAIRS.read_text(encoding="utf-8").split("-- statement-break"):
            old.execute(statement)
        self.assertEqual(old.execute("SELECT drive, outcome_kind, outcome FROM maintenance_runs WHERE id='kept'").fetchone(),
                         ("D", "problems_reported", "kept text"))
        self.assertEqual(old.execute("SELECT count(*) FROM sqlite_master WHERE name='maintenance_runs_by_started'").fetchone()[0], 1)
        old.close()

    def test_installed_app_history_is_bounded_and_consistent(self):
        self.db.execute("INSERT INTO installed_apps_seen(name_key,name,publisher,first_seen_utc,last_seen_utc) VALUES(?,?,?,?,?)",
                        ("fixture app", "Fixture App", "Fixture Ltd", NOW, NOW))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO installed_apps_seen(name_key,name,first_seen_utc,last_seen_utc) VALUES(?,?,?,?)",
                            ("fixture app", "Again", NOW, NOW))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE installed_apps_seen SET installed=0 WHERE name_key='fixture app'")
        self.db.execute("UPDATE installed_apps_seen SET installed=0, gone_since_utc=? WHERE name_key='fixture app'", (NOW,))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO installed_apps_seen(name_key,name,first_seen_utc,last_seen_utc) VALUES(?,?,?,?)",
                            ("", "Empty", NOW, NOW))
        self.assertEqual(self.db.execute("SELECT count(*) FROM installed_apps_seen WHERE installed=0").fetchone()[0], 1)

    def test_hash_history_does_not_store_a_global_malicious_flag(self):
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(file_contents)")}
        self.assertNotIn("verdict", columns)
        self.assertNotIn("ignored", columns)


if __name__ == "__main__":
    unittest.main(verbosity=2)
