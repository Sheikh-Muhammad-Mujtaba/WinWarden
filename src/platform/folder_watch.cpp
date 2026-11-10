#include "platform/folder_watch.hpp"

#include <QDir>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {

FolderWatcher::FolderWatcher(QString folder, Callback callback) : folder_(std::move(folder)), callback_(std::move(callback)) {}

FolderWatcher::~FolderWatcher() { stop(); }

#ifdef Q_OS_WIN

bool FolderWatcher::supported() { return true; }

bool FolderWatcher::start(QString* error) {
    if (running_.load()) return true;
    const auto native = QDir::toNativeSeparators(folder_);
    // Directory handle for listing changes only. FILE_SHARE_DELETE keeps the watcher from blocking
    // the user from renaming or deleting the folder.
    HANDLE directory = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), FILE_LIST_DIRECTORY,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (directory == INVALID_HANDLE_VALUE) {
        if (error) *error = QStringLiteral("Cannot watch this folder (Windows error %1)").arg(GetLastError());
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(directory, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(directory);
        if (error) *error = QStringLiteral("Only plain local folders can be watched (not links or junctions)");
        return false;
    }
    HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent) {
        CloseHandle(directory);
        if (error) *error = QStringLiteral("Cannot create the watcher (Windows error %1)").arg(GetLastError());
        return false;
    }
    directory_ = directory;
    stop_event_ = stopEvent;
    stopping_.store(false);
    running_.store(true);
    thread_ = std::thread([this] { loop(); });
    return true;
}

void FolderWatcher::loop() {
    constexpr DWORD kFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE |
                              FILE_NOTIFY_CHANGE_CREATION;
    constexpr DWORD kBufferBytes = 64 * 1024;
    auto* directory = static_cast<HANDLE>(directory_);
    auto* stopEvent = static_cast<HANDLE>(stop_event_);
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<DWORD> buffer(kBufferBytes / sizeof(DWORD));
    auto fail = [this](const QString& message) {
        if (callback_ && !stopping_.load()) callback_({WatchEvent::Kind::failed, {}, message});
    };
    if (!ioEvent) fail(QStringLiteral("Cannot create the watcher (Windows error %1)").arg(GetLastError()));
    while (ioEvent && !stopping_.load()) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = ioEvent;
        ResetEvent(ioEvent);
        if (!ReadDirectoryChangesW(directory, buffer.data(), kBufferBytes, TRUE, kFilter, nullptr, &overlapped, nullptr)) {
            fail(QStringLiteral("The folder can no longer be watched (Windows error %1)").arg(GetLastError()));
            break;
        }
        const HANDLE waits[2] = {ioEvent, stopEvent};
        const DWORD waited = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (waited != WAIT_OBJECT_0) {
            CancelIoEx(directory, &overlapped);
            DWORD ignored = 0;
            GetOverlappedResult(directory, &overlapped, &ignored, TRUE);
            break;
        }
        DWORD bytes = 0;
        if (!GetOverlappedResult(directory, &overlapped, &bytes, FALSE)) {
            fail(QStringLiteral("The folder can no longer be watched (Windows error %1)").arg(GetLastError()));
            break;
        }
        if (bytes == 0) {
            // The change buffer overflowed: the system dropped events. Never treat that as "no changes".
            if (callback_) callback_({WatchEvent::Kind::overflow, {}, QStringLiteral("The system dropped change notifications")});
            continue;
        }
        const auto* base = reinterpret_cast<const BYTE*>(buffer.data());
        DWORD offset = 0;
        for (;;) {
            const auto* record = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + offset);
            const bool added = record->Action == FILE_ACTION_ADDED || record->Action == FILE_ACTION_MODIFIED ||
                               record->Action == FILE_ACTION_RENAMED_NEW_NAME;
            if (added && callback_) {
                const auto relative = QString::fromWCharArray(record->FileName, static_cast<int>(record->FileNameLength / sizeof(WCHAR)));
                callback_({WatchEvent::Kind::changed, QDir::fromNativeSeparators(QDir::toNativeSeparators(folder_) + u'\\' + relative), {}});
            }
            if (record->NextEntryOffset == 0) break;
            offset += record->NextEntryOffset;
        }
    }
    if (ioEvent) CloseHandle(ioEvent);
    running_.store(false);
}

void FolderWatcher::stop() {
    stopping_.store(true);
    if (stop_event_) SetEvent(static_cast<HANDLE>(stop_event_));
    if (thread_.joinable()) thread_.join();
    if (directory_) CloseHandle(static_cast<HANDLE>(directory_));
    if (stop_event_) CloseHandle(static_cast<HANDLE>(stop_event_));
    directory_ = nullptr;
    stop_event_ = nullptr;
    running_.store(false);
}

#else

bool FolderWatcher::supported() { return false; }
bool FolderWatcher::start(QString* error) {
    if (error) *error = QStringLiteral("Watched folders are not available on this platform yet");
    return false;
}
void FolderWatcher::loop() {}
void FolderWatcher::stop() { stopping_.store(true); }

#endif

} // namespace zeroday
