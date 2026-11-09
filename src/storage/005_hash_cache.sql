-- Fast repeat scans: a complete SHA-256 may be reused when the same file (volume
-- serial + file ID) still has the same size, modified time and created time.
-- Stores no path and no verdict. Deep scans and the Settings switch bypass it.
CREATE TABLE hash_cache (
    identity TEXT PRIMARY KEY NOT NULL,
    size_bytes INTEGER NOT NULL CHECK(size_bytes >= 0),
    modified_ms INTEGER NOT NULL,
    created_ms INTEGER NOT NULL,
    sha256 TEXT NOT NULL CHECK(length(sha256)=64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    cached_utc TEXT NOT NULL
);
