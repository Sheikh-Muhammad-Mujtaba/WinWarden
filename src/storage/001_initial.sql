-- Application executes each statement separately inside one migration transaction.
-- File hashes identify bytes. Verdicts/dispositions belong to evidence and user actions.
CREATE TABLE scans (
    id TEXT PRIMARY KEY NOT NULL,
    started_utc TEXT NOT NULL,
    finished_utc TEXT,
    platform TEXT NOT NULL,
    mode TEXT NOT NULL CHECK(mode IN ('quick','standard','custom')),
    state TEXT NOT NULL CHECK(state IN ('running','completed','partial','cancelled','failed','interrupted')),
    configuration_json TEXT NOT NULL DEFAULT '{}'
);
-- statement-break
CREATE TABLE file_contents (
    sha256 TEXT PRIMARY KEY NOT NULL CHECK(length(sha256)=64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    size_bytes INTEGER NOT NULL CHECK(size_bytes >= 0),
    first_seen_utc TEXT NOT NULL,
    last_seen_utc TEXT NOT NULL CHECK(last_seen_utc >= first_seen_utc)
);
-- statement-break
CREATE TABLE file_observations (
    id TEXT PRIMARY KEY NOT NULL,
    scan_id TEXT NOT NULL REFERENCES scans(id),
    platform_identity TEXT NOT NULL,
    observed_path TEXT NOT NULL,
    extension TEXT NOT NULL,
    sha256 TEXT REFERENCES file_contents(sha256),
    hash_state TEXT NOT NULL CHECK(hash_state IN ('complete','not_requested','skipped','failed','changed')),
    outcome TEXT NOT NULL CHECK(outcome IN ('completed','skipped','failed')),
    observed_utc TEXT NOT NULL,
    reason TEXT,
    UNIQUE(scan_id, platform_identity),
    UNIQUE(id, scan_id),
    CHECK((hash_state='complete' AND sha256 IS NOT NULL) OR (hash_state<>'complete' AND sha256 IS NULL))
);
-- statement-break
CREATE INDEX observations_by_hash ON file_observations(sha256, observed_utc);
-- statement-break
CREATE TABLE findings (
    id TEXT PRIMARY KEY NOT NULL,
    scan_id TEXT NOT NULL REFERENCES scans(id),
    file_observation_id TEXT,
    artifact_kind TEXT NOT NULL CHECK(artifact_kind IN ('local_file','browser_record','registry_record','network_endpoint')),
    evidence_digest TEXT NOT NULL CHECK(length(evidence_digest)=64 AND evidence_digest NOT GLOB '*[^0-9a-f]*'),
    evidence_grade TEXT NOT NULL CHECK(evidence_grade IN ('on-disk','file-pattern','persistence','contacted','dns-record','attempted','configured','referenced')),
    verdict TEXT NOT NULL CHECK(verdict IN ('unclassified','needs_review','known_malicious','known_benign')),
    indicator TEXT,
    indicator_tier TEXT,
    source TEXT NOT NULL,
    rule_id TEXT NOT NULL,
    rule_version TEXT NOT NULL,
    observed_utc TEXT NOT NULL,
    explanation TEXT NOT NULL,
    FOREIGN KEY(file_observation_id, scan_id) REFERENCES file_observations(id, scan_id),
    CHECK(artifact_kind<>'local_file' OR file_observation_id IS NOT NULL),
    UNIQUE(scan_id, evidence_digest, rule_id, rule_version)
);
-- statement-break
CREATE INDEX findings_by_file ON findings(file_observation_id);
-- statement-break
CREATE TABLE coverage (
    scan_id TEXT NOT NULL REFERENCES scans(id),
    check_id TEXT NOT NULL,
    state TEXT NOT NULL CHECK(state IN ('completed','partial','skipped','unsupported','failed','cancelled')),
    reason TEXT,
    PRIMARY KEY(scan_id, check_id)
);
-- statement-break
CREATE TABLE extension_statistics (
    scan_id TEXT NOT NULL REFERENCES scans(id),
    extension TEXT NOT NULL,
    discovered INTEGER NOT NULL DEFAULT 0 CHECK(discovered >= 0),
    completed INTEGER NOT NULL DEFAULT 0 CHECK(completed >= 0),
    skipped INTEGER NOT NULL DEFAULT 0 CHECK(skipped >= 0),
    failed INTEGER NOT NULL DEFAULT 0 CHECK(failed >= 0),
    hashed INTEGER NOT NULL DEFAULT 0 CHECK(hashed >= 0),
    bytes_read INTEGER NOT NULL DEFAULT 0 CHECK(bytes_read >= 0),
    PRIMARY KEY(scan_id, extension),
    CHECK(completed + skipped + failed <= discovered),
    CHECK(hashed <= completed)
);
-- statement-break
CREATE TABLE ignore_rules (
    id TEXT PRIMARY KEY NOT NULL,
    scope TEXT NOT NULL CHECK(scope IN ('finding','content_rule')),
    finding_id TEXT REFERENCES findings(id),
    sha256 TEXT REFERENCES file_contents(sha256),
    rule_id TEXT,
    created_utc TEXT NOT NULL,
    expires_utc TEXT,
    revoked_utc TEXT,
    reason TEXT NOT NULL,
    CHECK((scope='finding' AND finding_id IS NOT NULL AND sha256 IS NULL AND rule_id IS NULL)
       OR (scope='content_rule' AND finding_id IS NULL AND sha256 IS NOT NULL AND rule_id IS NOT NULL)),
    CHECK(expires_utc IS NULL OR expires_utc > created_utc)
);
-- statement-break
CREATE TABLE action_journal (
    id TEXT PRIMARY KEY NOT NULL,
    finding_id TEXT NOT NULL REFERENCES findings(id),
    action TEXT NOT NULL CHECK(action IN ('quarantine','restore','permanent_delete','ignore','unignore')),
    expected_sha256 TEXT REFERENCES file_contents(sha256),
    expected_identity TEXT,
    state TEXT NOT NULL CHECK(state IN ('prepared','copy_verified','source_removed','completed','failed','recovery_required')),
    requested_utc TEXT NOT NULL,
    updated_utc TEXT NOT NULL,
    confirmed_utc TEXT NOT NULL,
    detail TEXT NOT NULL DEFAULT '',
    CHECK(action IN ('ignore','unignore') OR (expected_sha256 IS NOT NULL AND expected_identity IS NOT NULL))
);
-- statement-break
CREATE TABLE quarantine_entries (
    id TEXT PRIMARY KEY NOT NULL,
    action_id TEXT NOT NULL UNIQUE REFERENCES action_journal(id),
    sha256 TEXT NOT NULL REFERENCES file_contents(sha256),
    vault_object_id TEXT NOT NULL UNIQUE,
    original_path TEXT NOT NULL,
    original_identity TEXT NOT NULL,
    metadata_json TEXT NOT NULL,
    state TEXT NOT NULL CHECK(state IN ('pending','stored','restored','deleted','recovery_required')),
    created_utc TEXT NOT NULL,
    updated_utc TEXT NOT NULL
);
-- statement-break
CREATE TABLE network_sessions (
    id TEXT PRIMARY KEY NOT NULL,
    started_utc TEXT NOT NULL,
    finished_utc TEXT,
    provider TEXT NOT NULL,
    visibility_note TEXT NOT NULL
);
-- statement-break
CREATE TABLE network_observations (
    id TEXT PRIMARY KEY NOT NULL,
    session_id TEXT NOT NULL REFERENCES network_sessions(id),
    protocol TEXT NOT NULL CHECK(protocol IN ('tcp','udp')),
    address_family INTEGER NOT NULL CHECK(address_family IN (4,6)),
    kind TEXT NOT NULL CHECK(kind IN ('listener','connection','bound_socket')),
    pid INTEGER CHECK(pid >= 0),
    process_started_utc TEXT,
    process_path TEXT,
    local_address TEXT NOT NULL,
    local_port INTEGER NOT NULL CHECK(local_port BETWEEN 0 AND 65535),
    remote_address TEXT,
    remote_port INTEGER CHECK(remote_port BETWEEN 0 AND 65535),
    socket_state TEXT NOT NULL,
    observed_utc TEXT NOT NULL,
    source TEXT NOT NULL,
    visibility_note TEXT NOT NULL DEFAULT ''
);
-- statement-break
CREATE INDEX network_by_time ON network_observations(session_id, observed_utc);
-- statement-break
CREATE TABLE network_finding_links (
    observation_id TEXT NOT NULL REFERENCES network_observations(id),
    finding_id TEXT NOT NULL REFERENCES findings(id),
    PRIMARY KEY(observation_id, finding_id)
);
