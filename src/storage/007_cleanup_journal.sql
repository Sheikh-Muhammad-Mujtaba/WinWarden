-- Batch removal (M19): one row per confirmed batch and one per listed item.
-- Every item is written as 'pending' before the batch starts, set to 'started'
-- immediately before it is touched and to its outcome right after. Recovery turns
-- 'pending' into 'skipped' and 'started' into 'interrupted'; it never repeats an
-- action. Paths and registry paths are sensitive local data; nothing leaves the PC.
CREATE TABLE cleanup_batches (
    id TEXT PRIMARY KEY NOT NULL,
    source TEXT NOT NULL CHECK(source IN ('storage_usage','duplicates','cleanup_cache','ai_history','old_logs',
                                           'dependency_folder','leftover_folder','leftover_registry','registry_restore')),
    mode TEXT NOT NULL CHECK(mode IN ('recycle_bin','permanent','restore')),
    item_count INTEGER NOT NULL CHECK(item_count >= 0),
    total_bytes INTEGER NOT NULL CHECK(total_bytes >= 0),
    state TEXT NOT NULL CHECK(state IN ('running','completed','cancelled','interrupted')),
    confirmed_utc TEXT NOT NULL,
    finished_utc TEXT
);
-- statement-break
CREATE TABLE cleanup_actions (
    id TEXT PRIMARY KEY NOT NULL,
    batch_id TEXT NOT NULL REFERENCES cleanup_batches(id),
    position INTEGER NOT NULL CHECK(position >= 0),
    target_kind TEXT NOT NULL CHECK(target_kind IN ('file','folder_contents','folder_tree','registry_key')),
    action TEXT NOT NULL CHECK(action IN ('recycle','permanent_delete','registry_delete','registry_restore','none')),
    target TEXT NOT NULL CHECK(length(target) > 0),
    confirmed_root TEXT,
    expected_bytes INTEGER NOT NULL DEFAULT 0 CHECK(expected_bytes >= 0),
    expected_modified_ms INTEGER NOT NULL DEFAULT 0,
    expected_sha256 TEXT CHECK(expected_sha256 IS NULL OR (length(expected_sha256) = 64 AND expected_sha256 NOT GLOB '*[^0-9a-f]*')),
    state TEXT NOT NULL CHECK(state IN ('pending','started','removed','partial','skipped','failed','interrupted','restored')),
    reason TEXT NOT NULL DEFAULT '',
    bytes_removed INTEGER NOT NULL DEFAULT 0 CHECK(bytes_removed >= 0),
    backup_path TEXT,
    backup_sha256 TEXT CHECK(backup_sha256 IS NULL OR (length(backup_sha256) = 64 AND backup_sha256 NOT GLOB '*[^0-9a-f]*')),
    updated_utc TEXT NOT NULL,
    UNIQUE(batch_id, position),
    CHECK(action NOT IN ('registry_delete','registry_restore') OR target_kind = 'registry_key'),
    -- A registry key may only be touched after its backup was written and verified.
    CHECK(action <> 'registry_delete' OR state IN ('pending','skipped','failed') OR (backup_path IS NOT NULL AND backup_sha256 IS NOT NULL))
);
-- statement-break
CREATE INDEX cleanup_actions_by_state ON cleanup_actions(state);
-- statement-break
CREATE INDEX cleanup_actions_by_batch ON cleanup_actions(batch_id, position);
