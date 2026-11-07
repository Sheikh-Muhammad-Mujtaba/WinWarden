"""Schema invariants using in-memory synthetic data; no user files or profiles."""
from pathlib import Path
import sqlite3
import unittest

SCHEMA = Path(__file__).resolve().parents[1] / "src/storage/001_initial.sql"
REPORTS = SCHEMA.with_name("002_reports.sql")
DIGEST = "a" * 64
NOW = "2026-11-07T00:00:00Z"


class SchemaTests(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.db.execute("PRAGMA foreign_keys=ON")
        self.db.execute("BEGIN")
        for statement in SCHEMA.read_text(encoding="utf-8").split("-- statement-break"):
            self.db.execute(statement)
        for statement in REPORTS.read_text(encoding="utf-8").split("-- statement-break"):
            self.db.execute(statement)
        self.db.execute("PRAGMA user_version=2")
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
        self.assertEqual(self.db.execute("PRAGMA user_version").fetchone()[0], 2)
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

    def test_hash_history_does_not_store_a_global_malicious_flag(self):
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(file_contents)")}
        self.assertNotIn("verdict", columns)
        self.assertNotIn("ignored", columns)


if __name__ == "__main__":
    unittest.main(verbosity=2)
