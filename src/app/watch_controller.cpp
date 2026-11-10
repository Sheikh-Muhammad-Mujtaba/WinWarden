#include "app/watch_controller.hpp"

#include "app/scan_controller.hpp"
#include "platform/local_paths.hpp"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QTimeZone>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace zeroday {
namespace {

constexpr std::size_t kInboxLimit = 4096;  // events held between two drains; more counts as lost
constexpr int kDefaultTickMs = 500;

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString iso(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC).toString(Qt::ISODateWithMs); }
qint64 parseIso(const QString& text) {
    return text.isEmpty() ? 0 : QDateTime::fromString(text, Qt::ISODateWithMs).toMSecsSinceEpoch();
}
QString localText(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toLocalTime().toString(QStringLiteral("ddd d MMM, HH:mm:ss")) : QString();
}
QString cleaned(const QString& path) {
    auto text = QDir::cleanPath(QDir::fromNativeSeparators(path));
    if (text.size() > 3 && text.endsWith(u'/')) text.chop(1);
    return text;
}
quint64 asU64(const QVariantMap& map, const char* key) { return map.value(QLatin1String(key)).toULongLong(); }

struct Connection {
    QString name = uid();
    QSqlDatabase db;
    explicit Connection(const QString& path) : db(QSqlDatabase::addDatabase("QSQLITE", name)) {
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (db.open()) QSqlQuery(db).exec("PRAGMA foreign_keys=ON");
    }
    ~Connection() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
    bool exec(const QString& sql, const QVariantList& args, QString* error = nullptr) {
        QSqlQuery query(db);
        if (!query.prepare(sql)) { if (error) *error = query.lastError().text(); return false; }
        for (const auto& arg : args) query.addBindValue(arg);
        if (!query.exec()) { if (error) *error = query.lastError().text(); return false; }
        return true;
    }
};

} // namespace

WatchController::WatchController(bool ready, QString database, QObject* parent)
    : QObject(parent), ready_(ready), database_(std::move(database)) {
    if (ready_) app_data_ = QFileInfo(database_).absolutePath();
    timer_.setInterval(kDefaultTickMs);
    connect(&timer_, &QTimer::timeout, this, &WatchController::tick);
    notice_timer_.setSingleShot(true);
    notice_timer_.setInterval(notice_delay_ms_);
    connect(&notice_timer_, &QTimer::timeout, this, &WatchController::flushNotice);
    load();
}

WatchController::~WatchController() {
    timer_.stop();
    // Stop the watchers first (their callbacks hold this object), then any running check.
    for (auto& folder : folders_) folder->watcher.reset();
    if (worker_) worker_->requestCancel();
    if (thread_) {
        thread_->quit();
        thread_->wait(15'000);
    }
}

bool WatchController::supported() const { return FolderWatcher::supported(); }

void WatchController::load() {
    folders_.clear();
    if (!ready_) return;
    Connection connection(database_);
    QSqlQuery query(connection.db);
    if (!query.exec("SELECT id,path,enabled,created_utc,COALESCE(last_event_utc,'') FROM watched_folders ORDER BY created_utc, rowid"))
        return;
    while (query.next()) {
        auto folder = std::make_unique<Folder>();
        folder->id = query.value(0).toString();
        folder->path = query.value(1).toString();
        folder->enabled = query.value(2).toInt() != 0;
        folder->created_ms = parseIso(query.value(3).toString());
        folder->activity_ms = parseIso(query.value(4).toString());
        folder->queue = std::make_unique<WatchQueue>(queue_config_);
        folder->state = QStringLiteral("off");
        folders_.push_back(std::move(folder));
    }
}

void WatchController::start() {
    for (auto& folder : folders_)
        if (folder->enabled && !paused_) startWatching(*folder);
    timer_.start();
    emit changed();
}

void WatchController::configure(const WatchQueueConfig& queue, int tickMs, int noticeDelayMs) {
    queue_config_ = queue;
    notice_delay_ms_ = noticeDelayMs;
    notice_timer_.setInterval(noticeDelayMs);
    timer_.setInterval(std::max(10, tickMs));
    for (auto& folder : folders_) folder->queue = std::make_unique<WatchQueue>(queue_config_);
}

WatchController::Folder* WatchController::find(const QString& id) {
    for (auto& folder : folders_)
        if (folder->id == id) return folder.get();
    return nullptr;
}

QVariantMap WatchController::addFolder(const QString& input) {
    if (!ready_) return {{"ok", false}, {"message", tr("Local storage is unavailable, so watched folders are disabled.")}};
    const auto path = cleaned(input);
    if (path.isEmpty()) return {{"ok", false}, {"message", tr("Choose a folder first.")}};
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir()) return {{"ok", false}, {"message", tr("That is not an existing folder.")}};
    if (const auto problem = localPathProblem(path); !problem.isEmpty())
        return {{"ok", false}, {"message", tr("This folder cannot be watched: %1.").arg(problem)}};
    std::vector<std::string> existing;
    for (const auto& folder : folders_) existing.push_back(folder->path.toStdString());
    if (const auto why = watch_folder_problem(path.toStdString(), existing, app_data_.toStdString()); !why.empty())
        return {{"ok", false}, {"message", QString::fromStdString(why) + QStringLiteral(".")}};
    auto folder = std::make_unique<Folder>();
    folder->id = uid();
    folder->path = path;
    folder->created_ms = QDateTime::currentMSecsSinceEpoch();
    folder->queue = std::make_unique<WatchQueue>(queue_config_);
    folder->state = QStringLiteral("off");
    QString error;
    Connection connection(database_);
    if (!connection.exec("INSERT INTO watched_folders(id,path,enabled,created_utc) VALUES(?,?,0,?)",
                         {folder->id, folder->path, iso(folder->created_ms)}, &error))
        return {{"ok", false}, {"message", tr("The folder could not be saved: %1").arg(error)}};
    const auto id = folder->id;
    folders_.push_back(std::move(folder));
    emit changed();
    return {{"ok", true}, {"id", id}, {"message", tr("Folder added. Watching is off until you switch it on.")}};
}

bool WatchController::removeFolder(const QString& id) {
    for (auto it = folders_.begin(); it != folders_.end(); ++it) {
        if ((*it)->id != id) continue;
        (*it)->watcher.reset();
        rescans_.removeAll(id);
        if (ready_) {
            Connection connection(database_);
            connection.exec("DELETE FROM watched_folders WHERE id=?", {id});
        }
        folders_.erase(it);
        emit changed();
        return true;
    }
    return false;
}

bool WatchController::setEnabled(const QString& id, bool enabled) {
    auto* folder = find(id);
    if (!folder) return false;
    if (ready_) {
        Connection connection(database_);
        if (!connection.exec("UPDATE watched_folders SET enabled=? WHERE id=?", {enabled ? 1 : 0, id})) return false;
    }
    folder->enabled = enabled;
    if (enabled) {
        if (!paused_) startWatching(*folder);
        else folder->state = QStringLiteral("paused");
    } else {
        stopWatching(*folder, QStringLiteral("off"));
        folder->queue->clear();
        folder->message.clear();
    }
    emit changed();
    return true;
}

void WatchController::setPaused(bool paused) {
    if (paused == paused_) return;
    paused_ = paused;
    for (auto& folder : folders_) {
        if (!folder->enabled) continue;
        if (paused_) {
            stopWatching(*folder, QStringLiteral("paused"));
        } else {
            markGap(*folder, tr("Watching was paused: files that changed meanwhile were not checked."), false);
            startWatching(*folder);
        }
    }
    emit changed();
}

void WatchController::startWatching(Folder& folder) {
    folder.watcher.reset();
    folder.message.clear();
    if (!FolderWatcher::supported()) {
        folder.state = QStringLiteral("error");
        folder.message = tr("Watching folders is not available on this platform yet.");
        return;
    }
    if (const auto problem = localPathProblem(folder.path); !problem.isEmpty() || !QFileInfo(folder.path).isDir()) {
        folder.state = QStringLiteral("error");
        folder.message = problem.isEmpty() ? tr("The folder no longer exists.") : problem;
        return;
    }
    auto inbox = folder.inbox;
    const auto id = folder.id;
    auto watcher = std::make_unique<FolderWatcher>(folder.path, [this, inbox, id](const WatchEvent& event) {
        bool post = false;
        {
            std::lock_guard lock(inbox->mutex);
            switch (event.kind) {
            case WatchEvent::Kind::changed:
                if (inbox->events.size() < kInboxLimit) inbox->events.push_back(event);
                else inbox->lost = true;
                break;
            case WatchEvent::Kind::overflow: inbox->lost = true; break;
            case WatchEvent::Kind::failed: inbox->failed = true; inbox->failure = event.message; break;
            }
            if (!inbox->posted) { inbox->posted = true; post = true; }
        }
        if (post) QMetaObject::invokeMethod(this, [this, id] { drainInbox(id); }, Qt::QueuedConnection);
    });
    QString error;
    if (!watcher->start(&error)) {
        folder.state = QStringLiteral("error");
        folder.message = error;
        return;
    }
    folder.watcher = std::move(watcher);
    folder.state = QStringLiteral("watching");
}

void WatchController::stopWatching(Folder& folder, const QString& state) {
    folder.watcher.reset();
    {
        std::lock_guard lock(folder.inbox->mutex);
        folder.inbox->events.clear();
        folder.inbox->lost = folder.inbox->failed = false;
    }
    folder.state = state;
}

void WatchController::markGap(Folder& folder, const QString& why, bool announce) {
    const bool first = folder.gap.isEmpty();
    folder.gap = why;
    folder.queue->mark_overflow();
    // One notice when a gap appears (counts only); the page keeps showing it until a rescan.
    if (announce && first)
        emit eventRaised(NoticeKind::check_failed, NoticeSeverity::warning, tr("Watched folder coverage gap"),
                         tr("A watched folder may have unchecked files. Open Watched folders to check it again."));
}

void WatchController::drainInbox(const QString& id) {
    auto* folder = find(id);
    if (!folder) return;
    std::vector<WatchEvent> events;
    bool lost = false, failed = false;
    QString failure;
    {
        std::lock_guard lock(folder->inbox->mutex);
        events.swap(folder->inbox->events);
        lost = folder->inbox->lost; failed = folder->inbox->failed; failure = folder->inbox->failure;
        folder->inbox->lost = folder->inbox->failed = folder->inbox->posted = false;
    }
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto prefix = folder->path + u'/';
    const auto dataPrefix = app_data_.isEmpty() ? QString() : QDir::fromNativeSeparators(app_data_) + u'/';
    for (const auto& event : events) {
        if (!event.path.startsWith(prefix, Qt::CaseInsensitive)) continue;
        if (!dataPrefix.isEmpty() && event.path.startsWith(dataPrefix, Qt::CaseInsensitive)) continue;
        const auto result = folder->queue->add(event.path.toStdString(), now);
        if (result == QueueAdd::queued || result == QueueAdd::merged) folder->activity_ms = now;
    }
    if (lost) markGap(*folder, tr("Change notifications were lost (too many changes at once), so some new files may not have been checked."));
    if (folder->queue->overflowed() && folder->gap.isEmpty())
        markGap(*folder, tr("Too many changes were waiting, so some new files were not queued."));
    if (failed) {
        stopWatching(*folder, QStringLiteral("error"));
        folder->message = failure;
        markGap(*folder, tr("Watching stopped, so new files are not being checked."));
    }
    emit changed();
}

void WatchController::simulateOverflowForTest(const QString& id) {
    if (auto* folder = find(id)) {
        markGap(*folder, tr("Change notifications were lost (too many changes at once), so some new files may not have been checked."));
        emit changed();
    }
}

QVariantMap WatchController::rescan(const QString& id) {
    auto* folder = find(id);
    if (!folder) return {{"ok", false}, {"message", tr("Unknown folder.")}};
    if (const auto problem = localPathProblem(folder->path); !problem.isEmpty() || !QFileInfo(folder->path).isDir())
        return {{"ok", false}, {"message", tr("The folder cannot be checked: %1").arg(problem.isEmpty() ? tr("it no longer exists") : problem)}};
    if (rescans_.contains(id) || (thread_ && job_.folder == id && job_.files.isEmpty()))
        return {{"ok", true}, {"message", tr("A check of this folder is already queued.")}};
    rescans_.append(id);
    folder->last_result = tr("Folder check queued.");
    emit changed();
    return {{"ok", true}, {"message", tr("Folder check queued. It only reads files.")}};
}

bool WatchController::pickJob(Job* job) {
    while (!rescans_.isEmpty()) {
        const auto id = rescans_.takeFirst();
        if (find(id)) { *job = {id, {}}; return true; }
    }
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto count = folders_.size();
    for (std::size_t step = 0; step < count; ++step) {
        auto& folder = *folders_[(next_folder_ + step) % count];
        if (!folder.enabled || folder.state != QStringLiteral("watching") || folder.queue->size() == 0) continue;
        QStringList ready;
        for (const auto& name : folder.queue->take_settled(now)) {
            const auto path = QString::fromStdString(name);
            const QFileInfo info(path);
            if (!info.exists() || !info.isFile()) { folder.queue->done(name); continue; }  // gone or a folder
            QFile probe(path);
            if (!probe.open(QIODevice::ReadOnly)) {
                // Still being written or locked: try again after another quiet period, a few times.
                if (!folder.queue->defer(name, now)) {
                    ++folder.unreadable;
                    ++pending_unreadable_;
                    folder.gap = tr("Some files stayed locked and could not be read; check the folder again later.");
                }
                continue;
            }
            probe.close();
            folder.queue->done(name);
            ready.append(path);
        }
        if (ready.isEmpty()) continue;
        next_folder_ = (next_folder_ + step + 1) % count;
        *job = {folder.id, ready};
        return true;
    }
    return false;
}

void WatchController::tick() {
    if (!ready_ || paused_) return;
    if (thread_) return;
    if (busy_ && busy_()) return;
    Job job;
    if (pickJob(&job)) startJob(std::move(job));
    emit changed();
}

void WatchController::startJob(Job job) {
    auto* folder = find(job.folder);
    if (!folder) return;
    const bool rescan = job.files.isEmpty();
    job_ = job;
    totals_.clear();
    job_findings_.clear();
    folder->scanning = true;
    folder->last_result = rescan ? tr("Checking the whole folder...") : tr("Checking %1 new or changed file(s)...").arg(job.files.size());
    const auto scanId = uid();
    auto* thread = new QThread(this);
    auto* worker = new FileScanWorker(database_, scanId, folder->path);
    worker->setReuseHashes(true);
    if (!rescan) {
        worker->setExplicitFiles(job.files);
        worker->setBackgroundPriority(true);
        worker->setMaxHashWorkers(1);
    }
    thread_ = thread;
    worker_ = worker;
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &FileScanWorker::run);
    connect(worker, &FileScanWorker::totalsChanged, this, [this](const QVariantMap& totals, const QVariantList&) { onTotals(totals); });
    connect(worker, &FileScanWorker::findingReady, this, [this](const QVariantMap& finding) { job_findings_.append(finding); });
    connect(worker, &FileScanWorker::finished, worker, &QObject::deleteLater);
    connect(worker, &FileScanWorker::finished, thread, &QThread::quit);
    connect(worker, &FileScanWorker::finished, this, [this](bool cancelled, bool failed, const QString& message) { onFinished(cancelled, failed, message); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void WatchController::onTotals(const QVariantMap& totals) { totals_ = totals; }

void WatchController::onFinished(bool cancelled, bool failed, const QString& message) {
    worker_ = nullptr;
    auto* folder = find(job_.folder);
    const bool rescan = job_.files.isEmpty();
    const auto checked = asU64(totals_, "completed");
    const auto unreadable = asU64(totals_, "failed") + asU64(totals_, "skipped");
    quint64 review = 0, malicious = 0;
    QVariantList saved;
    for (const auto& item : job_findings_) {
        saved.append(item);
        const auto finding = item.toMap();
        if (finding.value(QStringLiteral("trusted")).toBool()) continue;
        ++review;
        malicious += finding.value(QStringLiteral("verdict")).toString() == QStringLiteral("known_malicious");
    }
    job_findings_.clear();
    pending_checked_ += checked;
    pending_review_ += review;
    pending_malicious_ += malicious;
    pending_unreadable_ += unreadable;
    if (folder) {
        folder->scanning = false;
        folder->checked += checked;
        folder->review += review;
        folder->unreadable += unreadable;
        folder->activity_ms = QDateTime::currentMSecsSinceEpoch();
        if (failed) {
            folder->last_result = tr("The check did not finish: %1").arg(message);
            folder->gap = tr("A check failed, so some files were not checked; check the folder again.");
        } else if (cancelled) {
            folder->last_result = tr("The check was cancelled; unchecked files are not clean.");
        } else {
            folder->last_result = tr("%1 file(s) checked, %2 could not be read, %3 need review.").arg(checked).arg(unreadable).arg(review);
            if (rescan) {
                // A completed full check closes the gap, unless it could not read everything.
                folder->queue->clear_overflow();
                folder->gap = unreadable ? tr("The last full check could not read %1 file(s).").arg(unreadable) : QString();
            }
        }
        saveActivity(*folder);
    }
    job_ = {};
    if (!saved.isEmpty()) emit findingsReady(saved);
    if (!notice_timer_.isActive()) notice_timer_.start();
    emit changed();
}

void WatchController::flushNotice() {
    // One summary per quiet period instead of one per file; counts only.
    notice_timer_.stop();
    const auto checked = std::exchange(pending_checked_, 0);
    const auto review = std::exchange(pending_review_, 0);
    const auto malicious = std::exchange(pending_malicious_, 0);
    const auto unreadable = std::exchange(pending_unreadable_, 0);
    if (malicious > 0) {
        emit eventRaised(NoticeKind::known_malicious, NoticeSeverity::high, tr("Published indicator match in a watched folder"),
                         tr("%1 item(s) match published spyware indicators. Review them now.").arg(malicious));
    } else if (review > 0) {
        emit eventRaised(NoticeKind::findings, NoticeSeverity::warning, tr("Items need review"),
                         tr("%1 new or changed file(s) in watched folders need review. A finding is a prompt to check, not proof of compromise.").arg(review));
    } else if (checked > 0 || unreadable > 0) {
        emit eventRaised(NoticeKind::scan_finished, unreadable ? NoticeSeverity::warning : NoticeSeverity::info,
                         tr("Watched folders checked"),
                         tr("%1 new or changed file(s) checked, %2 could not be read. Nothing was changed.").arg(checked).arg(unreadable));
    }
}

void WatchController::saveActivity(const Folder& folder) {
    if (!ready_) return;
    Connection connection(database_);
    connection.exec("UPDATE watched_folders SET last_event_utc=? WHERE id=?", {iso(folder.activity_ms), folder.id});
}

QVariantMap WatchController::toMap(const Folder& folder) const {
    QString stateText;
    if (!folder.enabled) stateText = tr("Not watching");
    else if (folder.state == QStringLiteral("paused")) stateText = tr("Paused");
    else if (folder.state == QStringLiteral("error")) stateText = tr("Error");
    else stateText = tr("Watching");
    return {
        {"id", folder.id}, {"path", folder.path}, {"enabled", folder.enabled}, {"state", folder.state}, {"stateText", stateText},
        {"message", folder.message}, {"gap", folder.gap}, {"rescanOffered", !folder.gap.isEmpty()},
        {"lastEvent", localText(folder.activity_ms)}, {"checked", folder.checked}, {"review", folder.review},
        {"unreadable", folder.unreadable},
        {"queued", folder.queued_override >= 0 ? folder.queued_override : static_cast<int>(folder.queue ? folder.queue->size() : 0)},
        {"scanning", folder.scanning}, {"lastResult", folder.last_result},
        {"ignoredTemporary", static_cast<qulonglong>(folder.queue ? folder.queue->ignored() : 0)}
    };
}

QVariantList WatchController::folders() const {
    QVariantList rows;
    for (const auto& folder : folders_) rows.append(toMap(*folder));
    return rows;
}

QString WatchController::summary() const {
    if (folders_.empty()) return tr("No folders are watched. Nothing is checked on its own.");
    int watching = 0;
    quint64 waiting = 0;
    for (const auto& folder : folders_) {
        watching += folder->enabled && folder->state == QStringLiteral("watching");
        waiting += folder->queue ? folder->queue->size() : 0;
    }
    if (paused_) return tr("Paused: %1 folder(s) are not being watched.").arg(folders_.size());
    return tr("%1 of %2 folder(s) watched, %3 file(s) waiting to be checked.").arg(watching).arg(folders_.size()).arg(waiting);
}

void WatchController::adoptForTest(const QVariantList& rows) {
    folders_.clear();
    for (const auto& item : rows) {
        const auto row = item.toMap();
        auto folder = std::make_unique<Folder>();
        folder->id = uid();
        folder->path = row.value("path").toString();
        folder->enabled = row.value("enabled", true).toBool();
        folder->state = row.value("state", folder->enabled ? "watching" : "off").toString();
        folder->checked = row.value("checked").toULongLong();
        folder->review = row.value("review").toULongLong();
        folder->unreadable = row.value("unreadable").toULongLong();
        folder->queued_override = row.value("queued", -1).toInt();
        folder->gap = row.value("gap").toString();
        folder->message = row.value("message").toString();
        folder->last_result = row.value("lastResult").toString();
        folder->scanning = row.value("scanning").toBool();
        folder->activity_ms = QDateTime::currentMSecsSinceEpoch();
        folder->queue = std::make_unique<WatchQueue>(queue_config_);
        folders_.push_back(std::move(folder));
    }
    emit changed();
}

} // namespace zeroday
