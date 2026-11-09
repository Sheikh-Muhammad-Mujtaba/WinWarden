#pragma once
#include <QString>
#include <cstdint>
#include <string>
#include <vector>

namespace zeroday {

// One directory entry read from directory metadata only; no file is opened.
struct DirItem {
    QString name;
    bool directory = false;
    bool link = false;         // junction, symbolic link or other non-cloud reparse point
    bool cloud = false;        // cloud-files placeholder (OneDrive and similar)
    bool recallOnOpen = false; // opening it would make the provider fetch data
    bool offline = false;      // content is not stored on this disk
    bool compressedOrSparse = false;
    std::uint64_t size = 0;        // logical size
    std::uint64_t allocation = 0;  // bytes allocated on disk
    std::int64_t modifiedMs = 0;   // UTC milliseconds since 1970
    std::int64_t createdMs = 0;
    std::uint64_t fileId = 0;      // 0 when the file system has no stable 64-bit ID
};

enum class ListResult { ok, unreadable, partial };

// Lists `folder` (no "." or ".."). Opening a directory reads no file contents and
// never follows a reparse point. `useIds`: fill fileId (NTFS only).
ListResult listDirectory(const QString& folder, std::vector<DirItem>& out, bool useIds, std::string* reason);

// True when the volume holding `path` is NTFS, whose 64-bit file IDs are stable.
bool hasStableFileIds(const QString& path);
// Volume serial number of the volume holding `path`, or 0.
std::uint32_t volumeSerial(const QString& path);

// Allocated size of a compressed or sparse file (metadata query; never used on
// cloud files, so nothing is downloaded). Returns `fallback` on failure.
std::uint64_t compressedSize(const QString& path, std::uint64_t fallback);

QString joinPath(const QString& folder, const QString& name);

} // namespace zeroday
