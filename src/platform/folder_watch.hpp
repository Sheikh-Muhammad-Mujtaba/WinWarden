#pragma once
#include <QString>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace zeroday {

// One change reported by the operating system for a watched folder tree. Only names are reported;
// no file is opened or read by the watcher.
struct WatchEvent {
    enum class Kind { changed, overflow, failed };
    Kind kind = Kind::changed;
    QString path;     // absolute path using '/' (changed)
    QString message;  // reason (failed)
};

// Watches one folder tree with ReadDirectoryChangesW on its own thread (Windows). The callback runs
// on that thread and must only hand the event over (queue it); it must not block.
//
// QFileSystemWatcher was rejected: it is not recursive, reports only "folder changed" without file
// names, and has a small per-process handle budget, so new files could not be named reliably.
// An OS buffer overflow is reported as Kind::overflow: events were lost and the caller must treat
// that as a coverage gap. Added, modified and renamed-to files are reported; removals are not.
class FolderWatcher {
public:
    using Callback = std::function<void(const WatchEvent&)>;
    FolderWatcher(QString folder, Callback callback);
    ~FolderWatcher();
    FolderWatcher(const FolderWatcher&) = delete;
    FolderWatcher& operator=(const FolderWatcher&) = delete;

    // False with `error` set when the folder cannot be watched (or on a platform without support).
    bool start(QString* error);
    void stop();
    [[nodiscard]] bool running() const { return running_.load(); }
    [[nodiscard]] static bool supported();

private:
    void loop();

    QString folder_;
    Callback callback_;
    std::atomic_bool running_{false};
    std::atomic_bool stopping_{false};
    std::thread thread_;
    void* directory_ = nullptr;   // HANDLE
    void* stop_event_ = nullptr;  // HANDLE
};

} // namespace zeroday
