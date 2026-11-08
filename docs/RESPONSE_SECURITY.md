# Windows file response

Response is restricted to a saved local-file finding with a complete SHA-256.
Browser records, registry records and sockets cannot be response targets.
Confirmation names the exact saved path and hash. Permanent deletion requires an
additional acknowledgement. Nothing is deleted automatically.

The service rejects remote/device/ADS paths, protected Windows/application/data
locations, reparse points, multiple hard links, alternate streams, changed content,
changed identity, unavailable permissions and ambiguous paths. Each ancestor is
opened without delete sharing and checked by its final handle path. The source is
held without write/delete sharing, hashed, and rechecked immediately before its
entry is removed using SetFileInformationByHandle.

Quarantine copies main-stream bytes in bounded, Windows DPAPI-protected blocks
to a new UUID .zqv object. Vault ownership and protected ACLs admit only the
current user and SYSTEM; user execute permission is withheld on objects.
Copy bytes are flushed, decrypted and hashed back to the expected value before
the journal advances to copy_verified. SQLite uses synchronous FULL. Only then
can the original be removed. Metadata records original path, file identity,
hash, size, basic attributes and timestamps.

Restore verifies vault contents and writes a CREATE_NEW destination. It never
overwrites. Failed partial writes are removed through their open handle; the
vault copy remains. Restored files have restricted permissions with execute
permission withheld, rather than their original ACL. The encrypted vault copy is
retained after restore. Preserve this Windows account's DPAPI keys for recovery.
The SQLite metadata itself is not encrypted.

Restart recovery marks interrupted actions for review and preserves surviving
originals and vault objects. It never completes a pending source deletion.
Explicit restore revalidates the vault and refuses corrupt/incomplete objects.
An interrupted permanent deletion can require manual review; the journal does
not pretend that the original can be recovered. This is not secure erasure.

Synthetic tests exercise normal quarantine/restore, explicit delete, changed
content, hard links, ADS, protected destinations, source/ancestor rename attempts,
an actual NTFS junction, confirmation mismatch, copy/write corruption, failed
journal progress, interrupted stages before/after removal, restore collision and
failed restore cleanup. Windows symbolic-link creation is skipped if this user's
token lacks its privilege; junction refusal is tested independently.
Fault injection models interrupted stages and storage failures; these are not
physical power-loss, full-disk, hostile-kernel, or independent security audits.

Implementation references:

- [Windows DPAPI](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)
- [Handle-based operations](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-setfileinformationbyhandle)
- [Windows file sharing](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew)

## Explicit vault-copy deletion

The redesigned Quarantine view can permanently delete a selected encrypted vault
copy. This is separate from deleting an original finding's path. Selection is
by vault-entry ID, with the original evidence path and SHA-256 shown for
confirmation. Only stored/restored entries are eligible. The service locks the
vault's parent chain, opens the exact opaque object with no reparse traversal,
checks identity/type/links/streams/restricted permissions and decrypts to verify
the expected content hash before recording durable intent and removing by handle.
Original and restored paths are not opened for deletion. An interruption marks
the exact entry for review; restart never deletes a surviving copy. This operation
has no Undo and makes no secure-erasure guarantee. Tests cover mismatched hashes,
cancellation, repeat requests, restored-file preservation and interruptions before
and after vault removal.
