-- "Mark as safe": a reversible user disposition over exact content (SHA-256).
-- It never changes findings.verdict and never hides a published indicator match.
-- No foreign key to file_contents so an imported trust list can name content not yet seen.
CREATE TABLE trusted_content (
    id TEXT PRIMARY KEY NOT NULL,
    sha256 TEXT NOT NULL CHECK(length(sha256)=64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    created_utc TEXT NOT NULL,
    revoked_utc TEXT,
    note TEXT NOT NULL DEFAULT '' CHECK(length(note) <= 500),
    example_path TEXT,
    CHECK(revoked_utc IS NULL OR revoked_utc >= created_utc)
);
-- statement-break
CREATE UNIQUE INDEX trusted_content_active ON trusted_content(sha256) WHERE revoked_utc IS NULL;
