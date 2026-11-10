#pragma once
#include "core/notification_policy.hpp"
#include "core/watch_policy.hpp"
#include "platform/folder_watch.hpp"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

class QThread;

namespace zeroday {
class FileScanWorker;

// Watched folders (PLAN.md section 13). The user picks local folders; while watching is switched on,
// new and changed files are queued, debounced until they settle, and checked READ-ONLY through the
// same file check as the Scan center (hash, rules, published indicators); findings are saved as usual.
// Nothing here quarantines, deletes, moves or repairs a file. This is not real-time (on-access)
// protection: files are checked a few seconds after they stop changing, and changes can be missed
// (the app is closed, watching is paused, or the system drops notifications). Missed changes are
// shown as a coverage gap with a folder rescan, never hidden. Events carry counts, never paths.
class WatchController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
public:
    WatchController(bool ready, QString database, QObject* parent = nullptr);
    ~WatchController() override;

    QVariantList folders() const;
    bool paused() const { return paused_; }
    bool available() const { return ready_; }
    bool supported() const;
    QString summary() const;

    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
    // New folders start switched off. Returns {ok, message, id}.
    Q_INVOKABLE QVariantMap addFolder(const QString& path);
    Q_INVOKABLE bool removeFolder(const QString& id);
    Q_INVOKABLE bool setEnabled(const QString& id, bool enabled);
    // Stops every watcher until resumed; lasts until resumed or the app restarts. Changes made while
    // paused are not checked: resuming flags that as a coverage gap with a rescan.
    Q_INVOKABLE void setPaused(bool paused);
    // Queues a read-only check of every file in the folder (clears the gap when it completes).
    Q_INVOKABLE QVariantMap rescan(const QString& id);

    // Starts the watchers of enabled folders and the periodic queue check.
    void start();
    // Evaluates the queues once (the timer calls this).
    void tick();
    // Another heavy check (a manual scan) is running: queues keep filling, nothing is read.
    void setBusyProbe(std::function<bool()> probe) { busy_ = std::move(probe); }
    // Timing and bounds; tests shorten them. Clears the queues, so call before watching starts.
    void configure(const WatchQueueConfig& queue, int tickMs, int noticeDelayMs);

    // Tests: show prepared rows without storage or watchers. Keys: path, enabled, state, checked,
    // review, unreadable, queued, gap, message, lastResult, scanning.
    void adoptForTest(const QVariantList& rows);
    // Tests: behaves like the system reporting lost change notifications for this folder.
    void simulateOverflowForTest(const QString& id);
    // Tests: sends the pending summary notification now.
    void flushNoticeForTest() { flushNotice(); }
    [[nodiscard]] bool workerRunningForTest() const { return !thread_.isNull(); }

signals:
    void changed();
    // Findings saved by a watched-folder check (to join the live findings list).
    void findingsReady(const QVariantList& findings);
    // Counts only; never a path.
    void eventRaised(NoticeKind kind, NoticeSeverity severity, const QString& title, const QString& body);

private:
    struct Inbox {
        std::mutex mutex;
        std::vector<WatchEvent> events;
        bool lost = false, failed = false, posted = false;
        QString failure;
    };
    struct Folder {
        QString id, path;
        bool enabled = false;
        qint64 created_ms = 0, activity_ms = 0;
        std::unique_ptr<FolderWatcher> watcher;
        std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();
        std::unique_ptr<WatchQueue> queue;
        QString state, message, gap, last_result;
        quint64 checked = 0, review = 0, unreadable = 0;
        int queued_override = -1;  // tests
        bool scanning = false;
    };
    struct Job {
        QString folder;
        QStringList files;  // empty: a rescan of the whole folder
    };
    Folder* find(const QString& id);
    QVariantMap toMap(const Folder& folder) const;
    void load();
    void startWatching(Folder& folder);
    void stopWatching(Folder& folder, const QString& state);
    void drainInbox(const QString& id);
    void markGap(Folder& folder, const QString& why, bool announce = true);
    void startJob(Job job);
    void onTotals(const QVariantMap& totals);
    void onFinished(bool cancelled, bool failed, const QString& message);
    void flushNotice();
    void saveActivity(const Folder& folder);
    bool pickJob(Job* job);

    bool ready_ = false, paused_ = false;
    QString database_, app_data_;
    std::vector<std::unique_ptr<Folder>> folders_;
    WatchQueueConfig queue_config_;
    QTimer timer_, notice_timer_;
    int notice_delay_ms_ = 20'000;
    std::function<bool()> busy_;
    QList<QString> rescans_;
    // The one running check.
    QPointer<QThread> thread_;
    QPointer<FileScanWorker> worker_;
    Job job_;
    QVariantMap totals_;
    QVariantList job_findings_;
    quint64 pending_checked_ = 0, pending_review_ = 0, pending_malicious_ = 0, pending_unreadable_ = 0;
    std::size_t next_folder_ = 0;
};

} // namespace zeroday
