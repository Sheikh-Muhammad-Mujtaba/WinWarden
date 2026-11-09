#include "platform/storage_walk.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#else
#include <filesystem>
#include <sys/stat.h>
#endif

namespace zeroday {
namespace {

constexpr qint64 kProgressIntervalMs = 250;

struct Pending {
    std::uint32_t folder;
    QString path;
    bool in_downloads;
    bool system;
};

QString join(const QString& folder, const QString& name) {
    return folder.endsWith(u'/') ? folder + name : folder + u'/' + name;
}

bool isDownloads(const QString& name) { return name.compare(QStringLiteral("Downloads"), Qt::CaseInsensitive) == 0; }

#ifdef Q_OS_WIN
constexpr DWORD kRecallOnOpen = 0x00040000;        // FILE_ATTRIBUTE_RECALL_ON_OPEN
constexpr DWORD kRecallOnDataAccess = 0x00400000;  // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
constexpr DWORD kCloudTag = 0x9000001A;            // IO_REPARSE_TAG_CLOUD
constexpr DWORD kCloudTagMask = 0xFFFF0FFF;        // ignores the IO_REPARSE_TAG_CLOUD_1..F sub-tags
constexpr std::size_t kListBufferBytes = 64 * 1024;
constexpr std::int64_t kWindowsToUnixTicks = 116444736000000000LL;
constexpr std::int64_t kTicksPerSecond = 10000000LL;

std::int64_t unixTime(const LARGE_INTEGER& time) {
    return time.QuadPart > kWindowsToUnixTicks ? (time.QuadPart - kWindowsToUnixTicks) / kTicksPerSecond : 0;
}

std::wstring native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }

bool isNtfs(const QString& root) {
    wchar_t volume[MAX_PATH]{};
    wchar_t fileSystem[MAX_PATH]{};
    if (!GetVolumePathNameW(native(root).c_str(), volume, MAX_PATH)) return false;
    if (!GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, nullptr, fileSystem, MAX_PATH)) return false;
    return std::wstring(fileSystem) == L"NTFS";
}
#endif

} // namespace

void walkStorage(const QString& root, storage::Analyzer& analyzer, const std::atomic_bool& cancel,
                 const StorageProgress& progress) {
    QElapsedTimer clock;
    clock.start();
    std::vector<Pending> stack{{analyzer.root(), QDir::cleanPath(root), false, false}};
    const auto report = [&](const QString& folder) {
        if (progress && clock.elapsed() >= kProgressIntervalMs) { progress(analyzer.summary(), folder); clock.restart(); }
    };
#ifdef Q_OS_WIN
    // NTFS file IDs are unique per volume, so hard links are counted once there.
    // FAT and exFAT have no stable IDs and ReFS needs 128-bit IDs: no de-duplication.
    const bool useIds = isNtfs(root);
    std::vector<unsigned char> buffer(kListBufferBytes);
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
    while (!stack.empty()) {
        if (cancel) { analyzer.set_cancelled(); break; }
        const auto current = std::move(stack.back());
        stack.pop_back();
        report(current.path);
        // Opening a directory for listing reads no file contents. The handle never
        // follows a reparse point: junctions and links were filtered before here.
        HANDLE handle = CreateFileW(native(current.path).c_str(), FILE_LIST_DIRECTORY,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            const auto code = GetLastError();
            analyzer.add_unreadable(current.folder, code == ERROR_ACCESS_DENIED
                ? "Access denied: not counted" : "Cannot open folder (Windows error " + std::to_string(code) + "): not counted");
            continue;
        }
        bool first = true;
        for (;;) {
            if (!GetFileInformationByHandleEx(handle, first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo,
                                              buffer.data(), static_cast<DWORD>(buffer.size()))) {
                const auto code = GetLastError();
                if (code != ERROR_NO_MORE_FILES)
                    analyzer.add_unreadable(current.folder, "Listing stopped early (Windows error " + std::to_string(code) + "): partly counted");
                break;
            }
            first = false;
            for (auto* entry = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(buffer.data());;) {
                const QString name = QString::fromWCharArray(entry->FileName, static_cast<qsizetype>(entry->FileNameLength / sizeof(wchar_t)));
                const DWORD attributes = entry->FileAttributes;
                const bool directory = attributes & FILE_ATTRIBUTE_DIRECTORY;
                const bool reparse = attributes & FILE_ATTRIBUTE_REPARSE_POINT;
                // For reparse points, EaSize holds the reparse tag.
                const bool cloud = reparse && (entry->EaSize & kCloudTagMask) == kCloudTag;
                if (name == QStringLiteral(".") || name == QStringLiteral("..")) {
                    // skip
                } else if (directory) {
                    if (reparse && !(cloud && !(attributes & kRecallOnOpen))) analyzer.add_skipped_link();
                    else {
                        const auto child = analyzer.add_folder(current.folder, name.toStdString());
                        const bool system = current.system || (current.folder == analyzer.root() &&
                            name.compare(QStringLiteral("Windows"), Qt::CaseInsensitive) == 0);
                        stack.push_back({child, join(current.path, name), current.in_downloads || isDownloads(name), system});
                    }
                } else if (reparse && !cloud) {
                    analyzer.add_skipped_link();
                } else {
                    const auto logical = static_cast<std::uint64_t>(entry->EndOfFile.QuadPart);
                    auto onDisk = static_cast<std::uint64_t>(entry->AllocationSize.QuadPart);
                    const bool placeholder = cloud || (attributes & (FILE_ATTRIBUTE_OFFLINE | kRecallOnDataAccess | kRecallOnOpen));
                    if (!placeholder && (attributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE))) {
                        // Metadata query only; never used on cloud files, so nothing is downloaded.
                        DWORD high = 0;
                        const DWORD low = GetCompressedFileSizeW(native(join(current.path, name)).c_str(), &high);
                        if (low != INVALID_FILE_SIZE || GetLastError() == NO_ERROR)
                            onDisk = (static_cast<std::uint64_t>(high) << 32) | low;
                    }
                    const auto nameUtf8 = name.toStdString();
                    analyzer.add_file(current.folder, nameUtf8, logical, onDisk, unixTime(entry->LastWriteTime),
                                      storage::categorize(nameUtf8, current.in_downloads, current.system),
                                      useIds ? static_cast<std::uint64_t>(entry->FileId.QuadPart) : 0, placeholder);
                }
                if (!entry->NextEntryOffset) break;
                entry = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(reinterpret_cast<unsigned char*>(entry) + entry->NextEntryOffset);
            }
            if (cancel) break;
        }
        CloseHandle(handle);
    }
    SetThreadErrorMode(oldMode, nullptr);
#else
    namespace fs = std::filesystem;
    while (!stack.empty()) {
        if (cancel) { analyzer.set_cancelled(); break; }
        const auto current = std::move(stack.back());
        stack.pop_back();
        report(current.path);
        std::error_code ec;
        fs::directory_iterator it(current.path.toStdString(), fs::directory_options::none, ec);
        if (ec) { analyzer.add_unreadable(current.folder, ec.message() + ": not counted"); continue; }
        for (const fs::directory_iterator end; it != end; it.increment(ec)) {
            const auto status = it->symlink_status(ec);
            const auto name = QString::fromStdString(it->path().filename().string());
            if (fs::is_symlink(status)) { analyzer.add_skipped_link(); continue; }
            if (fs::is_directory(status)) {
                const auto child = analyzer.add_folder(current.folder, name.toStdString());
                stack.push_back({child, join(current.path, name), current.in_downloads || isDownloads(name), false});
                continue;
            }
            struct stat info {};
            if (lstat(it->path().c_str(), &info) != 0) continue;
            analyzer.add_file(current.folder, name.toStdString(), static_cast<std::uint64_t>(info.st_size),
                              static_cast<std::uint64_t>(info.st_blocks) * 512, info.st_mtime,
                              storage::categorize(name.toStdString(), current.in_downloads, false),
                              info.st_nlink > 1 ? static_cast<std::uint64_t>(info.st_ino) : 0);
        }
        if (ec) analyzer.add_unreadable(current.folder, ec.message() + ": partly counted");
    }
#endif
    analyzer.finish();
    if (progress) progress(analyzer.summary(), {});
}

} // namespace zeroday
