#include "platform/dir_listing.hpp"

#include <QDir>
#include <QFileInfo>
#include <string>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#else
#include <filesystem>
#include <sys/stat.h>
#endif

namespace zeroday {
namespace {
#ifdef Q_OS_WIN
constexpr DWORD kRecallOnOpen = 0x00040000;        // FILE_ATTRIBUTE_RECALL_ON_OPEN
constexpr DWORD kRecallOnDataAccess = 0x00400000;  // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
constexpr DWORD kCloudTag = 0x9000001A;            // IO_REPARSE_TAG_CLOUD
constexpr DWORD kCloudTagMask = 0xFFFF0FFF;        // ignores the IO_REPARSE_TAG_CLOUD_1..F sub-tags
constexpr std::size_t kListBufferBytes = 64 * 1024;
constexpr std::int64_t kWindowsToUnixTicks = 116444736000000000LL;
constexpr std::int64_t kTicksPerMs = 10000LL;

std::int64_t unixMs(const LARGE_INTEGER& time) {
    return time.QuadPart > kWindowsToUnixTicks ? (time.QuadPart - kWindowsToUnixTicks) / kTicksPerMs : 0;
}

std::wstring native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }

bool volumeInfo(const QString& path, DWORD* serial, std::wstring* fileSystem) {
    wchar_t volume[MAX_PATH]{};
    wchar_t name[MAX_PATH]{};
    if (!GetVolumePathNameW(native(path).c_str(), volume, MAX_PATH)) return false;
    if (!GetVolumeInformationW(volume, nullptr, 0, serial, nullptr, nullptr, name, MAX_PATH)) return false;
    if (fileSystem) *fileSystem = name;
    return true;
}
#endif
} // namespace

QString joinPath(const QString& folder, const QString& name) {
    return folder.endsWith(u'/') ? folder + name : folder + u'/' + name;
}

#ifdef Q_OS_WIN
std::uint64_t compressedSize(const QString& path, std::uint64_t fallback) {
    DWORD high = 0;
    const DWORD low = GetCompressedFileSizeW(native(path).c_str(), &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR) return fallback;
    return (static_cast<std::uint64_t>(high) << 32) | low;
}

bool hasStableFileIds(const QString& path) {
    DWORD serial = 0;
    std::wstring fileSystem;
    return volumeInfo(path, &serial, &fileSystem) && fileSystem == L"NTFS";
}

std::uint32_t volumeSerial(const QString& path) {
    DWORD serial = 0;
    return volumeInfo(path, &serial, nullptr) ? serial : 0;
}

ListResult listDirectory(const QString& folder, std::vector<DirItem>& out, bool useIds, std::string* reason) {
    out.clear();
    HANDLE handle = CreateFileW(native(folder).c_str(), FILE_LIST_DIRECTORY,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const auto code = GetLastError();
        if (reason) *reason = code == ERROR_ACCESS_DENIED ? "Access denied" : "Cannot open folder (Windows error " + std::to_string(code) + ")";
        return ListResult::unreadable;
    }
    std::vector<unsigned char> buffer(kListBufferBytes);
    auto result = ListResult::ok;
    for (bool first = true;; first = false) {
        if (!GetFileInformationByHandleEx(handle, first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo,
                                          buffer.data(), static_cast<DWORD>(buffer.size()))) {
            const auto code = GetLastError();
            if (code != ERROR_NO_MORE_FILES) {
                if (reason) *reason = "Listing stopped early (Windows error " + std::to_string(code) + ")";
                result = first ? ListResult::unreadable : ListResult::partial;
            }
            break;
        }
        for (auto* entry = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(buffer.data());;) {
            DirItem item;
            item.name = QString::fromWCharArray(entry->FileName, static_cast<qsizetype>(entry->FileNameLength / sizeof(wchar_t)));
            if (item.name != QStringLiteral(".") && item.name != QStringLiteral("..")) {
                const DWORD attributes = entry->FileAttributes;
                const bool reparse = attributes & FILE_ATTRIBUTE_REPARSE_POINT;
                // For reparse points, EaSize holds the reparse tag.
                item.cloud = reparse && (entry->EaSize & kCloudTagMask) == kCloudTag;
                item.link = reparse && !item.cloud;
                item.directory = attributes & FILE_ATTRIBUTE_DIRECTORY;
                item.recallOnOpen = attributes & kRecallOnOpen;
                item.offline = attributes & (FILE_ATTRIBUTE_OFFLINE | kRecallOnDataAccess);
                item.compressedOrSparse = attributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE);
                item.size = static_cast<std::uint64_t>(entry->EndOfFile.QuadPart);
                item.allocation = static_cast<std::uint64_t>(entry->AllocationSize.QuadPart);
                item.modifiedMs = unixMs(entry->LastWriteTime);
                item.createdMs = unixMs(entry->CreationTime);
                if (useIds) item.fileId = static_cast<std::uint64_t>(entry->FileId.QuadPart);
                out.push_back(std::move(item));
            }
            if (!entry->NextEntryOffset) break;
            entry = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(reinterpret_cast<unsigned char*>(entry) + entry->NextEntryOffset);
        }
    }
    CloseHandle(handle);
    return result;
}
#else
std::uint64_t compressedSize(const QString&, std::uint64_t fallback) { return fallback; }
bool hasStableFileIds(const QString&) { return true; }
std::uint32_t volumeSerial(const QString& path) {
    struct stat info {};
    return stat(path.toStdString().c_str(), &info) == 0 ? static_cast<std::uint32_t>(info.st_dev) : 0;
}

ListResult listDirectory(const QString& folder, std::vector<DirItem>& out, bool useIds, std::string* reason) {
    namespace fs = std::filesystem;
    out.clear();
    std::error_code ec;
    fs::directory_iterator it(folder.toStdString(), fs::directory_options::none, ec);
    if (ec) { if (reason) *reason = ec.message(); return ListResult::unreadable; }
    for (const fs::directory_iterator end; it != end; it.increment(ec)) {
        DirItem item;
        item.name = QString::fromStdString(it->path().filename().string());
        struct stat info {};
        if (lstat(it->path().c_str(), &info) != 0) continue;
        item.link = S_ISLNK(info.st_mode);
        item.directory = S_ISDIR(info.st_mode);
        item.size = static_cast<std::uint64_t>(info.st_size);
        item.allocation = static_cast<std::uint64_t>(info.st_blocks) * 512;
        item.modifiedMs = static_cast<std::int64_t>(info.st_mtime) * 1000;
        item.createdMs = item.modifiedMs;
        if (useIds && info.st_nlink > 1) item.fileId = static_cast<std::uint64_t>(info.st_ino);
        out.push_back(std::move(item));
    }
    if (ec) { if (reason) *reason = ec.message(); return ListResult::partial; }
    return ListResult::ok;
}
#endif

} // namespace zeroday
