#include "app/scan_controller.hpp"
#include <QCoreApplication>
#include "platform/local_paths.hpp"
#include "platform/file_signature.hpp"
#include "core/file_rules.hpp"
#include "core/resource_policy.hpp"
#include "platform/system_profile.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QSettings>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <QVariant>

#include <deque>
#include <exception>
#include <QSet>
#include <thread>
#include <vector>
#include <utility>
#include <filesystem>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

QString nowUtc() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString stripBraces(const QUuid& uuid) {
    return uuid.toString(QUuid::WithoutBraces);
}

QString normalizedIdentity(const QFileInfo& info) {
    QString path = info.canonicalFilePath();
    if (path.isEmpty()) path = info.absoluteFilePath();
    path = QDir::cleanPath(path);
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    return QStringLiteral("path:%1").arg(path);
}

QString extensionForPath(const QString& path) {
    return QString::fromStdString(extension_category(path.toStdString()));
}

QString sha256Text(const QString& text) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString findingRuleFor(const QFileInfo& info, QString* evidence, QString* explanation, bool* name_only) {
    const auto result = classify_local_file(info.absoluteFilePath().toStdString());
    if (!result) return {};
    *evidence = QString::fromStdString(result->evidence);
    *explanation = QString::fromStdString(result->explanation);
    *name_only = result->name_only;
    return QString::fromStdString(result->rule_id);
}

struct DirEntry {
    QString path;
    bool directory = false;
    QString problem;  // non-empty: excluded, recorded as a coverage gap
};

// Lists one directory. On Windows the attributes come with the listing
// (FindFirstFileExW, large fetch), so no extra system call is made per entry.
QList<DirEntry> listDirectory(const QString& directory, QString* error) {
    QList<DirEntry> entries;
#ifdef Q_OS_WIN
    const auto pattern = QDir::toNativeSeparators(directory + QStringLiteral("/*")).toStdWString();
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        const auto code = GetLastError();
        if (code != ERROR_FILE_NOT_FOUND) *error = QStringLiteral("Cannot list folder (Windows error %1)").arg(code);
        return entries;
    }
    constexpr DWORD kRecallFlags = FILE_ATTRIBUTE_OFFLINE | 0x40000 /* RECALL_ON_OPEN */ | 0x400000 /* RECALL_ON_DATA_ACCESS */;
    do {
        const auto name = QString::fromWCharArray(data.cFileName);
        if (name == QStringLiteral(".") || name == QStringLiteral("..")) continue;
        DirEntry entry{directory + u'/' + name, (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, {}};
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            entry.problem = QStringLiteral("Reparse point, junction, cloud placeholder, or symlink excluded");
        else if (data.dwFileAttributes & kRecallFlags)
            entry.problem = QStringLiteral("Offline/cloud-recall path excluded");
        entries.append(std::move(entry));
    } while (FindNextFileW(find, &data));
    const auto code = GetLastError();
    FindClose(find);
    if (code != ERROR_NO_MORE_FILES) *error = QStringLiteral("Folder listing stopped early (Windows error %1)").arg(code);
#else
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory.toStdString(), ec), end; !ec && it != end; it.increment(ec)) {
        DirEntry entry{QString::fromStdString(it->path().string()), it->is_directory(ec), {}};
        if (it->is_symlink(ec)) entry.problem = QStringLiteral("Symbolic link excluded");
        entries.append(std::move(entry));
    }
    if (ec) *error = QString::fromStdString(ec.message());
#endif
    return entries;
}

bool execPrepared(QSqlQuery& query, const QString& sql, const QVariantList& values, QString* error) {
    if (!query.prepare(sql)) {
        if (error) *error = query.lastError().text();
        return false;
    }
    for (int i = 0; i < values.size(); ++i) query.bindValue(i, values.at(i));
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    query.finish();
    return true;
}

quint64 valueAsU64(const QVariantMap& map, const QString& key) {
    return map.value(key).toULongLong();
}

void closeAndRemove(QSqlDatabase& db, const QString& connection_name) {
    db.close();
    db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection_name);
}





} // namespace

ExtensionStatsModel::ExtensionStatsModel(QObject* parent) : QAbstractListModel(parent) {}

int ExtensionStatsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : rows_.size();
}

QVariant ExtensionStatsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const auto& row = rows_.at(index.row());
    switch (role) {
    case ExtensionRole: return row.extension;
    case DiscoveredRole: return QVariant::fromValue(row.discovered);
    case CompletedRole: return QVariant::fromValue(row.completed);
    case SkippedRole: return QVariant::fromValue(row.skipped);
    case FailedRole: return QVariant::fromValue(row.failed);
    case HashedRole: return QVariant::fromValue(row.hashed);
    case BytesReadRole: return QVariant::fromValue(row.bytes_read);
    default: return {};
    }
}

QHash<int, QByteArray> ExtensionStatsModel::roleNames() const {
    return {
        {ExtensionRole, "extension"},
        {DiscoveredRole, "discovered"},
        {CompletedRole, "completed"},
        {SkippedRole, "skipped"},
        {FailedRole, "failed"},
        {HashedRole, "hashed"},
        {BytesReadRole, "bytesRead"}
    };
}

void ExtensionStatsModel::replaceFromVariant(const QVariantList& rows) {
    beginResetModel();
    rows_.clear();
    rows_.reserve(rows.size());
    for (const auto& value : rows) {
        const auto map = value.toMap();
        rows_.append({
            map.value(QStringLiteral("extension")).toString(),
            valueAsU64(map, QStringLiteral("discovered")),
            valueAsU64(map, QStringLiteral("completed")),
            valueAsU64(map, QStringLiteral("skipped")),
            valueAsU64(map, QStringLiteral("failed")),
            valueAsU64(map, QStringLiteral("hashed")),
            valueAsU64(map, QStringLiteral("bytesRead"))
        });
    }
    endResetModel();
}

void ExtensionStatsModel::clear() {
    beginResetModel();
    rows_.clear();
    endResetModel();
}

FileObservationModel::FileObservationModel(QObject* parent) : QAbstractListModel(parent) {}

int FileObservationModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : rows_.size();
}

QVariant FileObservationModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const auto& row = rows_.at(index.row());
    switch (role) {
    case PathRole: return row.value(QStringLiteral("path"));
    case ExtensionRole: return row.value(QStringLiteral("extension"));
    case OutcomeRole: return row.value(QStringLiteral("outcome"));
    case HashStateRole: return row.value(QStringLiteral("hashState"));
    case Sha256Role: return row.value(QStringLiteral("sha256"));
    case HistoryRole: return row.value(QStringLiteral("history"));
    case ReasonRole: return row.value(QStringLiteral("reason"));
    case ObservedUtcRole: return row.value(QStringLiteral("observedUtc"));
    default: return {};
    }
}

QHash<int, QByteArray> FileObservationModel::roleNames() const {
    return {
        {PathRole, "path"},
        {ExtensionRole, "extension"},
        {OutcomeRole, "outcome"},
        {HashStateRole, "hashState"},
        {Sha256Role, "sha256"},
        {HistoryRole, "history"},
        {ReasonRole, "reason"},
        {ObservedUtcRole, "observedUtc"}
    };
}

void FileObservationModel::appendObservation(const QVariantMap& row) {
    const int insert_at = rows_.size();
    beginInsertRows({}, insert_at, insert_at);
    rows_.append(row);
    endInsertRows();
    if (rows_.size() > max_rows_) {
        beginRemoveRows({}, 0, 0);
        rows_.removeFirst();
        endRemoveRows();
    }
}

void FileObservationModel::clear() {
    beginResetModel();
    rows_.clear();
    endResetModel();
}

FindingModel::FindingModel(QObject* parent) : QAbstractListModel(parent) {}

int FindingModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : rows_.size();
}

QVariant FindingModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const auto& row = rows_.at(index.row());
    switch (role) {
    case IdRole: return row.value(QStringLiteral("id"));
    case PathRole: return row.value(QStringLiteral("path"));
    case RuleRole: return row.value(QStringLiteral("rule"));
    case EvidenceRole: return row.value(QStringLiteral("evidence"));
    case VerdictRole: return row.value(QStringLiteral("verdict"));
    case ExplanationRole: return row.value(QStringLiteral("explanation"));
    case Sha256Role: return row.value(QStringLiteral("sha256"));
    case IgnoredRole: return row.value(QStringLiteral("ignored"));
    case TierRole: return row.value(QStringLiteral("tier"));
    case ArtifactKindRole: return row.value(QStringLiteral("artifactKind"));
    case TrustedRole: return row.value(QStringLiteral("trusted"));
    case TrustedUtcRole: return row.value(QStringLiteral("trustedUtc"));
    case TrustNoteRole: return row.value(QStringLiteral("trustNote"));
    case TrustConflictRole: return row.value(QStringLiteral("trustConflict"));
    case ScanIdRole: return row.value(QStringLiteral("scanId"));
    default: return {};
    }
}

QHash<int, QByteArray> FindingModel::roleNames() const {
    return {
        {IdRole, "id"},
        {PathRole, "path"},
        {RuleRole, "rule"},
        {EvidenceRole, "evidence"},
        {VerdictRole, "verdict"},
        {ExplanationRole, "explanation"},
        {Sha256Role, "sha256"},
        {IgnoredRole, "ignored"},
        {TierRole, "tier"},
        {ArtifactKindRole, "artifactKind"},
        {TrustedRole, "trusted"},
        {TrustedUtcRole, "trustedUtc"},
        {TrustNoteRole, "trustNote"},
        {TrustConflictRole, "trustConflict"},
        {ScanIdRole, "scanId"}
    };
}

void FindingModel::appendFinding(const QVariantMap& row) {
    if (rows_.size() >= 1000) {
        beginRemoveRows({}, 0, 0); rows_.removeFirst(); endRemoveRows();
    }
    const int insert_at = rows_.size();
    beginInsertRows({}, insert_at, insert_at);
    rows_.append(row);
    endInsertRows();
}

bool FindingModel::markIgnored(const QString& id, bool ignored) {
    for (int row = 0; row < rows_.size(); ++row) {
        if (rows_.at(row).value(QStringLiteral("id")).toString() == id) {
            if (rows_.at(row).value("ignored").toBool() == ignored) return true;
            rows_[row][QStringLiteral("ignored")] = ignored;
            const auto index = createIndex(row, 0);
            emit dataChanged(index, index, {IgnoredRole});
            return true;
        }
    }
    return false;
}

int FindingModel::markTrusted(const QString& sha256, bool trusted, const QString& trusted_utc, const QString& note) {
    int delta = 0;
    for (int row = 0; row < rows_.size(); ++row) {
        auto& entry = rows_[row];
        if (entry.value(QStringLiteral("sha256")).toString() != sha256) continue;
        const bool before = entry.value(QStringLiteral("trusted")).toBool();
        // A published indicator match stays in review even when the user trusted the content.
        const bool published = entry.value(QStringLiteral("verdict")).toString() == QStringLiteral("known_malicious") ||
                               entry.value(QStringLiteral("tier")).toString() == QStringLiteral("vuln-driver");
        entry[QStringLiteral("trusted")] = trusted && !published;
        entry[QStringLiteral("trustConflict")] = trusted && published;
        entry[QStringLiteral("trustedUtc")] = trusted ? trusted_utc : QString{};
        entry[QStringLiteral("trustNote")] = trusted ? note : QString{};
        const auto index = createIndex(row, 0);
        emit dataChanged(index, index, {TrustedRole, TrustedUtcRole, TrustNoteRole, TrustConflictRole});
        delta += static_cast<int>(entry.value(QStringLiteral("trusted")).toBool()) - static_cast<int>(before);
    }
    return delta;
}

void FindingModel::clear() {
    beginResetModel();
    rows_.clear();
    endResetModel();
}

NetworkObservationModel::NetworkObservationModel(QObject* parent) : QAbstractListModel(parent) {}

int NetworkObservationModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : rows_.size();
}

QVariant NetworkObservationModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const auto& row = rows_.at(index.row());
    switch (role) {
    case ProtocolRole: return row.value(QStringLiteral("protocol"));
    case KindRole: return row.value(QStringLiteral("kind"));
    case LocalRole: return row.value(QStringLiteral("local"));
    case RemoteRole: return row.value(QStringLiteral("remote"));
    case StateRole: return row.value(QStringLiteral("state"));
    case PidRole: return row.value(QStringLiteral("pid"));
    case VisibilityRole: return row.value(QStringLiteral("visibility"));
    default: return {};
    }
}

QHash<int, QByteArray> NetworkObservationModel::roleNames() const {
    return {
        {ProtocolRole, "protocol"},
        {KindRole, "kind"},
        {LocalRole, "local"},
        {RemoteRole, "remote"},
        {StateRole, "state"},
        {PidRole, "pid"},
        {VisibilityRole, "visibility"}
    };
}

void NetworkObservationModel::replaceRows(const QList<QVariantMap>& rows) {
    beginResetModel();
    rows_ = rows;
    endResetModel();
}

FileScanWorker::FileScanWorker(QString database_path, QString scan_id, QString root_path, QString indicator_path)
    : database_path_(std::move(database_path)), scan_id_(std::move(scan_id)), root_path_(std::move(root_path)),
      indicator_path_(std::move(indicator_path)) {}

void FileScanWorker::requestCancel() {
    { std::lock_guard lock(pause_mutex_); cancel_requested_.store(true, std::memory_order_relaxed); }
    pause_condition_.notify_all();
}

void FileScanWorker::run() {
    QString error;
    const auto connection_name = QStringLiteral("scan-%1").arg(scan_id_);
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    db.setDatabaseName(database_path_);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!db.open()) {
        emit finished(false, true, db.lastError().text());
        closeAndRemove(db, connection_name);
        return;
    }

    {
        QSqlQuery pragma(db);
        if (!pragma.exec(QStringLiteral("PRAGMA foreign_keys=ON"))) {
            emit finished(false, true, pragma.lastError().text());
            closeAndRemove(db, connection_name);
            return;
        }
    }

    QFileInfo root_info(root_path_);
    if (!root_info.exists() || !root_info.isDir() || !localPathProblem(root_path_).isEmpty()) {
        emit finished(false, true, QStringLiteral("Selected root is not a readable directory"));
        closeAndRemove(db, connection_name);
        return;
    }
    if (!persistScanStart(db, &error)) {
        emit finished(false, true, error);
        closeAndRemove(db, connection_name);
        return;
    }

    if (!indicators_.load(indicator_path_)) {
        const bool updated = finishScan(db, u"failed", &error);
        Q_UNUSED(updated);
        closeAndRemove(db, connection_name);
        emit finished(false, true, "Indicator set unavailable: " + indicators_.error());
        return;
    }
    emit statusChanged(QStringLiteral("Discovering, hashing and matching published indicators"));
    ScanStatistics stats;
    bool failed = false;
    QString fail_message;

    QElapsedTimer updates, batchTime; updates.start(); batchTime.start();
    quint64 gaps = 0, duplicatePaths = 0, batch = 0;
    const auto dbRoot = QFileInfo(database_path_).absolutePath();
    QStringList pending{explicit_files_.isEmpty() ? root_info.absoluteFilePath() : QString()};
    auto coverage = [&](const QString& check, const QString& state, const QString& reason) {
        QSqlQuery query(db);
        if (!execPrepared(query, "INSERT OR REPLACE INTO coverage(scan_id,check_id,state,reason) VALUES(?,?,?,?)",
            {scan_id_, check, state, reason}, &error)) { failed = true; fail_message = error; }
    };
    // Parallel pipeline (PLAN.md §18/§20): this thread enumerates and owns the database;
    // a bounded pool of readers hashes files. A full queue makes enumeration wait.
    const auto system = detectSystemProfile(root_path_);
    const auto plan = plan_resources(system, background_ ? WorkPriority::background : WorkPriority::foreground, {max_hash_workers_});
    emit statusChanged(QStringLiteral("Discovering and hashing with %1 reader(s): %2")
                           .arg(plan.hash_workers).arg(QString::fromStdString(plan.reason)));
    coverage("resource-plan", "completed",
        QStringLiteral("%1 hash reader(s), queue %2; %3 disk; %4 physical cores; %5")
            .arg(plan.hash_workers).arg(plan.queue_capacity).arg(diskKindLabel(system.target_disk))
            .arg(system.physical_cores).arg(QString::fromStdString(plan.reason)));
    struct Task { QFileInfo info; QString identity; };
    struct Done { Task task; HashResult hash; };
    std::mutex queue_mutex;
    std::condition_variable task_ready, result_ready;
    std::deque<Task> tasks;
    std::deque<Done> results;
    bool closed = false;
    quint64 in_flight = 0, reused = 0;
    std::vector<std::jthread> readers;
    readers.reserve(plan.hash_workers);
    for (unsigned index = 0; index < plan.hash_workers; ++index) {
        readers.emplace_back([&] {
            for (;;) {
                Task task;
                {
                    std::unique_lock lock(queue_mutex);
                    task_ready.wait(lock, [&] { return closed || !tasks.empty(); });
                    if (tasks.empty()) return;
                    task = std::move(tasks.front());
                    tasks.pop_front();
                }
                task_ready.notify_all();  // a slot is free for the enumerator
                HashResult hash = cancel_requested_.load(std::memory_order_relaxed)
                    ? HashResult{QStringLiteral("skipped"), QStringLiteral("skipped"), {}, 0,
                                 QStringLiteral("Scan cancelled before hashing this file")}
                    : hashFile(task.info, task.identity);
                {
                    std::lock_guard lock(queue_mutex);
                    results.push_back({std::move(task), std::move(hash)});
                }
                result_ready.notify_one();
            }
        });
    }
    // Persists one finished file on this (database-owning) thread.
    auto handle = [&](Done& done) -> bool {
        const auto& info = done.task.info;
        auto& hash = done.hash;
        const auto path_for_counts = info.absoluteFilePath();
        try {
            stats.finish(path_for_counts.toStdString(),
                         hash.outcome == QStringLiteral("completed") ? Outcome::completed
                         : hash.outcome == QStringLiteral("skipped") ? Outcome::skipped
                                                                    : Outcome::failed,
                         hash.state == QStringLiteral("complete"), hash.bytes_read);
        } catch (const std::exception& exception) {
            fail_message = QString::fromUtf8(exception.what());
            return false;
        }
        bool seen_before = false;
        QString observation_id;
        if (!persistObservation(db, info, done.task.identity, &hash, &seen_before, &observation_id, &error)) {
            fail_message = error;
            return false;
        }
        if (reuse_hashes_ && hash.state == QStringLiteral("complete") && hash.bytes_read > 0 &&
            !storeCachedHash(db, info, done.task.identity, hash.sha256, &error)) {
            fail_message = error;
            return false;
        }
        HashMatch match{seen_before, false, Verdict::unclassified};
        const auto history = hash.sha256.isEmpty() ? QStringLiteral("Not hashed") : QString::fromStdString(history_label(match));
        if (stats.totals().discovered <= 500 || updates.elapsed() >= 100) emit observationReady({
            {QStringLiteral("path"), path_for_counts},
            {QStringLiteral("extension"), extensionForPath(path_for_counts)},
            {QStringLiteral("outcome"), hash.outcome},
            {QStringLiteral("hashState"), hash.state},
            {QStringLiteral("sha256"), hash.sha256},
            {QStringLiteral("history"), history},
            {QStringLiteral("reason"), hash.reason},
            {QStringLiteral("observedUtc"), nowUtc()}
        });
        QVariantMap finding;
        if (hash.state == QStringLiteral("complete") &&
            !persistHeuristicFinding(db, info, observation_id, hash.sha256, &finding, &error)) {
            fail_message = error;
            return false;
        }
        if (!finding.isEmpty()) emit findingReady(finding);
        if (updates.elapsed() >= 100) {
            emit currentPathChanged(path_for_counts);
            emit totalsChanged(totalsMap(stats), extensionRows(stats));
            updates.restart();
        }
        ++batch;
        if (batch >= 128 || batchTime.elapsed() >= 500) {
            if (!persistStatistics(db, stats, &error) || !db.commit() || !db.transaction()) {
                fail_message = error.isEmpty() ? db.lastError().text() : error;
                return false;
            }
            batch = 0; batchTime.restart();
        }
        return true;
    };
    // Handles every finished file; waits for at least one when `block` is set.
    auto drain = [&](bool block) {
        std::deque<Done> ready;
        {
            std::unique_lock lock(queue_mutex);
            if (block) result_ready.wait(lock, [&] { return !results.empty(); });
            ready.swap(results);
        }
        for (auto& done : ready) {
            --in_flight;
            if (!failed && !handle(done)) failed = true;
        }
    };
    auto submit = [&](Task task) {
        for (;;) {
            {
                std::lock_guard lock(queue_mutex);
                if (tasks.size() < plan.queue_capacity) { tasks.push_back(std::move(task)); ++in_flight; break; }
            }
            drain(true);  // queue full: persist finished files until a reader frees a slot
            if (failed) return;
        }
        task_ready.notify_one();
    };
    QSet<QString> seen_identities;
    if (!db.transaction()) { failed = true; fail_message = db.lastError().text(); }
    while (!failed && !pending.isEmpty()) {
        waitWhilePaused();
        if (cancel_requested_.load(std::memory_order_relaxed)) break;
        drain(false);
        const auto directory = pending.takeLast();
        QString listError;
        QList<DirEntry> entries;
        if (explicit_files_.isEmpty()) {
            entries = listDirectory(directory, &listError);
        } else {
            // Watched folders: the named files only. Each is checked for links and remote paths here,
            // right before it is read, and the app's own data folder is never read.
            for (const auto& file : explicit_files_) {
                DirEntry entry{QDir::fromNativeSeparators(file), false, {}};
                if (QFileInfo(file).isDir()) continue;
                entry.problem = localPathProblem(file);
                if (entry.problem.isEmpty() && entry.path.startsWith(dbRoot + u'/'))
                    entry.problem = QStringLiteral("App database and quarantine storage excluded");
                entries.append(std::move(entry));
            }
        }
        if (!listError.isEmpty()) { ++gaps; if (gaps <= 1000) coverage(directory, entries.isEmpty() ? "skipped" : "partial", listError); }
        if (directory == dbRoot) {
            ++gaps; if (gaps <= 1000) coverage("application-data", "skipped", "App database and quarantine storage excluded"); continue;
        }
        for (const auto& entry : entries) {
            if (failed || cancel_requested_.load(std::memory_order_relaxed)) break;
            if (entry.path == dbRoot) {
                ++gaps; if (gaps <= 1000) coverage("application-data", "skipped", "App database and quarantine storage excluded"); continue;
            }
            if (!entry.problem.isEmpty()) { ++gaps; if (gaps <= 1000) coverage(entry.path, "skipped", entry.problem); continue; }
            if (entry.directory) {
                if (pending.size() < 100000) pending.append(entry.path);
                else { ++gaps; coverage("directory-queue", "partial", "100,000 pending-directory limit reached"); }
                continue;
            }
            const QFileInfo info(entry.path);
            auto identity = fileIdentity(entry.path);
            if (identity.isEmpty()) identity = normalizedIdentity(info);
            if (seen_identities.contains(identity)) { ++duplicatePaths; continue; }
            seen_identities.insert(identity);
            stats.discover(entry.path.toStdString());
            QString cached;
            if (reuse_hashes_ && !lookupCachedHash(db, info, identity, &cached, &error)) { failed = true; fail_message = error; break; }
            if (!cached.isEmpty()) {
                // Unchanged file (same ID, size and times): reuse the earlier complete hash.
                ++reused;
                Done done{{info, identity}, {QStringLiteral("complete"), QStringLiteral("completed"), cached, 0,
                          QStringLiteral("Hash reused: file ID, size and times unchanged since it was last hashed")}};
                if (!handle(done)) { failed = true; break; }
                continue;
            }
            submit({info, identity});
        }
    }
    {
        std::lock_guard lock(queue_mutex);
        closed = true;
        if (failed) { in_flight -= tasks.size(); tasks.clear(); }
    }
    task_ready.notify_all();
    while (in_flight > 0) drain(true);
    readers.clear();  // joins every reader before the database closes
    if (reused) coverage("hash-reuse", "completed",
        QStringLiteral("%1 unchanged file(s) reused an earlier complete SHA-256 (file ID, size, modified and created "
                       "times matched). Turn off reuse in Settings or run a Deep scan to re-read every file.").arg(reused));

    coverage("filesystem-enumeration", cancel_requested_ ? "cancelled" : failed ? "failed" : gaps ? "partial" : "completed",
        QString("%1 excluded/unreadable paths; %2 duplicate identities counted once. First 1000 path gaps retained; inaccessible child counts are unknown.").arg(gaps).arg(duplicatePaths));
    coverage("sha256", cancel_requested_ ? "cancelled" : stats.totals().failed || stats.totals().skipped ? "partial" : "completed",
        QString("%1 complete hashes; %2 failed and %3 skipped files").arg(stats.totals().hashed).arg(stats.totals().failed).arg(stats.totals().skipped));
    if (!failed && !persistStatistics(db, stats, &error)) {
        failed = true;
        fail_message = error;
    }
    const bool cancelled = cancel_requested_.load(std::memory_order_relaxed) && !failed;
    const auto final_state = failed ? QStringLiteral("failed")
                           : cancelled ? QStringLiteral("cancelled")
                           : gaps || stats.totals().failed || stats.totals().skipped ? QStringLiteral("partial")
                                       : QStringLiteral("completed");
    if (!finishScan(db, final_state, &error) && !failed) {
        failed = true;
        fail_message = error;
    }

    if (!db.commit()) { failed = true; fail_message = db.lastError().text(); db.rollback(); }
    statements_.clear();
    closeAndRemove(db, connection_name);
    emit totalsChanged(totalsMap(stats), extensionRows(stats));
    emit currentPathChanged({});
    emit finished(cancelled, failed, failed ? fail_message
                             : cancelled ? QStringLiteral("Scan cancelled; completed observations were preserved")
                                         : QStringLiteral("Scan %1; review coverage in saved history").arg(final_state));
}

FileScanWorker::HashResult FileScanWorker::hashFile(const QFileInfo& info, const QString& identity) {
#ifdef Q_OS_WIN
    const auto path = QDir::toNativeSeparators(info.absoluteFilePath());
    struct Handle { HANDLE value = INVALID_HANDLE_VALUE; ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); } } handle;
    handle.value = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle.value == INVALID_HANDLE_VALUE) return {"failed", "failed", {}, 0, QString("Cannot safely open file (Windows error %1)").arg(GetLastError())};
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (!GetFileInformationByHandle(handle.value, &before) || (before.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        return {"skipped", "skipped", {}, 0, "File identity or type cannot be verified"};
    const auto actual = QString("win:%1:%2:%3").arg(before.dwVolumeSerialNumber).arg(before.nFileIndexHigh).arg(before.nFileIndexLow);
    wchar_t finalName[32768]{};
    const DWORD length = GetFinalPathNameByHandleW(handle.value, finalName, 32768, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    auto finalPath = QString::fromWCharArray(finalName, length < 32768 ? length : 0);
    if (finalPath.startsWith("\\\\?\\")) finalPath.remove(0, 4);
    if (actual != identity || !length || length >= 32768 || QDir::fromNativeSeparators(finalPath).compare(info.absoluteFilePath(), Qt::CaseInsensitive) != 0)
        return {"changed", "failed", {}, 0, "File path or identity changed before hashing"};
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    QByteArray buffer(1024 * 1024, '\0'); quint64 total = 0;
    for (;;) {
        waitWhilePaused();
        if (cancel_requested_) return {"skipped", "skipped", {}, total, "Cancelled during hashing"};
        DWORD read = 0;
        if (!ReadFile(handle.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr))
            return {"failed", "failed", {}, total, QString("Read failed (Windows error %1)").arg(GetLastError())};
        if (!read) break;
        total += read; hasher.addData(QByteArrayView(buffer.constData(), read));
    }
    if (!GetFileInformationByHandle(handle.value, &after) || before.nFileSizeHigh != after.nFileSizeHigh ||
        before.nFileSizeLow != after.nFileSizeLow || CompareFileTime(&before.ftLastWriteTime, &after.ftLastWriteTime) != 0 ||
        total != ((static_cast<quint64>(before.nFileSizeHigh) << 32) | before.nFileSizeLow))
        return {"changed", "failed", {}, total, "File changed during hashing"};
    return {"complete", "completed", QString::fromLatin1(hasher.result().toHex()), total, {}};
#else
    const auto before_size = static_cast<quint64>(info.size());
    const auto before_modified = info.lastModified();
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return {QStringLiteral("failed"), QStringLiteral("failed"), {}, 0, file.errorString()};
    }

    QCryptographicHash hasher(QCryptographicHash::Sha256);
    quint64 bytes_read = 0;
    while (!file.atEnd()) {
        waitWhilePaused();
        if (cancel_requested_.load(std::memory_order_relaxed)) {
            return {QStringLiteral("skipped"), QStringLiteral("skipped"), {}, bytes_read,
                    QStringLiteral("Scan cancelled while hashing this file")};
        }
        const QByteArray chunk = file.read(1024 * 1024);
        if (chunk.isEmpty() && file.error() != QFile::NoError) {
            return {QStringLiteral("failed"), QStringLiteral("failed"), {}, bytes_read, file.errorString()};
        }
        bytes_read += static_cast<quint64>(chunk.size());
        hasher.addData(chunk);
    }

    const QFileInfo after(info.absoluteFilePath());
    if (static_cast<quint64>(after.size()) != before_size || after.lastModified() != before_modified || fileIdentity(info.absoluteFilePath()) != identity) {
        return {QStringLiteral("changed"), QStringLiteral("failed"), {}, bytes_read,
                QStringLiteral("File changed while it was being hashed")};
    }

    return {QStringLiteral("complete"), QStringLiteral("completed"),
            QString::fromLatin1(hasher.result().toHex()), bytes_read, {}};
#endif
}

QSqlQuery* FileScanWorker::prepared(QSqlDatabase& db, const QString& sql, QString* error) {
    auto it = statements_.find(sql);
    if (it == statements_.end()) {
        QSqlQuery query(db);
        if (!query.prepare(sql)) {
            if (error) *error = query.lastError().text();
            return nullptr;
        }
        it = statements_.insert(sql, query);
    }
    return &it.value();
}

bool FileScanWorker::runPrepared(QSqlDatabase& db, const QString& sql, const QVariantList& values, QString* error) {
    auto* query = prepared(db, sql, error);
    if (!query) return false;
    for (int i = 0; i < values.size(); ++i) query->bindValue(i, values.at(i));
    if (!query->exec()) {
        if (error) *error = query->lastError().text();
        return false;
    }
    query->finish();
    return true;
}

bool FileScanWorker::lookupCachedHash(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                      QString* sha256, QString* error) {
    auto* query = prepared(db, QStringLiteral("SELECT sha256 FROM hash_cache WHERE identity=? AND size_bytes=? AND modified_ms=? AND created_ms=?"), error);
    if (!query) return false;
    query->bindValue(0, identity);
    query->bindValue(1, static_cast<qlonglong>(info.size()));
    query->bindValue(2, info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch());
    query->bindValue(3, info.birthTime(QTimeZone::UTC).toMSecsSinceEpoch());
    if (!query->exec()) { if (error) *error = query->lastError().text(); return false; }
    if (query->next()) *sha256 = query->value(0).toString();
    query->finish();
    return true;
}

bool FileScanWorker::storeCachedHash(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                     const QString& sha256, QString* error) {
    return runPrepared(db,
        QStringLiteral("INSERT OR REPLACE INTO hash_cache(identity,size_bytes,modified_ms,created_ms,sha256,cached_utc) VALUES(?,?,?,?,?,?)"),
        {identity, static_cast<qlonglong>(info.size()), info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch(),
         info.birthTime(QTimeZone::UTC).toMSecsSinceEpoch(), sha256, nowUtc()}, error);
}

bool FileScanWorker::persistScanStart(QSqlDatabase& db, QString* error) {
    QSqlQuery query(db);
    return execPrepared(query,
        QStringLiteral("INSERT INTO scans(id, started_utc, platform, mode, state, configuration_json) VALUES(?,?,?,?,?,?)"),
        {scan_id_, nowUtc(), QStringLiteral("windows"), QStringLiteral("custom"), QStringLiteral("running"),
         QString::fromUtf8(QJsonDocument::fromVariant(QVariantMap{{"collector", "filesystem_inventory_v2"}, {"root", root_path_}, {"files", static_cast<int>(explicit_files_.size())}}).toJson(QJsonDocument::Compact))},
        error);
}

bool FileScanWorker::persistObservation(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                        HashResult* hash, bool* seen_before, QString* observation_id, QString* error) {
    const auto observed = nowUtc();
    if (hash->state == QStringLiteral("complete")) {
        auto* query = prepared(db, QStringLiteral("SELECT first_seen_utc FROM file_contents WHERE sha256=?"), error);
        if (!query) return false;
        query->bindValue(0, hash->sha256);
        if (!query->exec()) {
            if (error) *error = query->lastError().text();
            return false;
        }
        *seen_before = query->next();
        query->finish();

        if (!runPrepared(db,
            QStringLiteral("INSERT OR IGNORE INTO file_contents(sha256,size_bytes,first_seen_utc,last_seen_utc) VALUES(?,?,?,?)"),
            {hash->sha256, QVariant::fromValue(static_cast<qlonglong>(info.size())), observed, observed}, error))
            return false;
        if (!runPrepared(db,
            QStringLiteral("UPDATE file_contents SET last_seen_utc=? WHERE sha256=?"),
            {observed, hash->sha256}, error))
            return false;
    } else {
        *seen_before = false;
    }

    *observation_id = stripBraces(QUuid::createUuid());
    return runPrepared(db,
        QStringLiteral("INSERT INTO file_observations(id,scan_id,platform_identity,observed_path,extension,sha256,hash_state,outcome,observed_utc,reason) "
                       "VALUES(?,?,?,?,?,?,?,?,?,?)"),
        {*observation_id, scan_id_, identity, info.absoluteFilePath(), extensionForPath(info.absoluteFilePath()),
         hash->sha256.isEmpty() ? QVariant{} : QVariant(hash->sha256), hash->state, hash->outcome, observed,
         hash->reason.isEmpty() ? QVariant{} : QVariant(hash->reason)},
        error);
}

bool FileScanWorker::persistHeuristicFinding(QSqlDatabase& db, const QFileInfo& info, const QString& scan_observation_id,
                                             const QString& sha256, QVariantMap* finding, QString* error) {
    QString evidence;
    QString explanation;
    bool name_only = false;
    auto rule = findingRuleFor(info, &evidence, &explanation, &name_only);
    QString indicator = extensionForPath(info.absoluteFilePath()), tier = "heuristic-review",
        source = "zeroday-scanner-local-heuristics", verdict = "needs_review", version = "3";
    bool published_match = false;
    if (!rule.isEmpty() && name_only && is_windows_system_location(info.absoluteFilePath().toStdString())) {
        // Name-only heuristics on Microsoft-signed system files are informational, not review items.
        const auto signature = verifyFileSignature(info.absoluteFilePath());
        explanation += QStringLiteral(" Signature: %1.").arg(signature.detail);
        if (isMicrosoftSigned(signature)) {
            verdict = QStringLiteral("unclassified");
            tier = QStringLiteral("heuristic-info");
            explanation += QStringLiteral(" Recorded as informational because Microsoft signed this Windows system file; "
                                          "a signature is evidence about the publisher, not proof of safety.");
        }
    }
    if (const auto* match = indicators_.matchHash(sha256)) {
        published_match = true;
        rule = match->tier == "vuln-driver" ? "published-vulnerable-driver-hash" : "published-sample-hash";
        evidence = "on-disk"; indicator = match->value; tier = match->tier; source = match->source; version = indicators_.asOf();
        verdict = match->tier == "vuln-driver" ? "needs_review" : "known_malicious";
        explanation = match->tier == "vuln-driver" ? "Exact published hash of a legitimate but vulnerable driver. Presence alone is not proof of spyware or exploitation." :
            "Complete SHA-256 matches a published spyware sample indicator. The match identifies content, not whether it executed.";
    }
    if (rule.isEmpty()) return true;

    // User trust ("Mark as safe") applies to exact content and never hides a published indicator.
    QString trusted_utc, trust_note;
    {
        auto* trust = prepared(db, QStringLiteral("SELECT created_utc, note FROM trusted_content WHERE sha256=? AND revoked_utc IS NULL"), error);
        if (!trust) return false;
        trust->bindValue(0, sha256);
        if (!trust->exec()) { if (error) *error = trust->lastError().text(); return false; }
        if (trust->next()) { trusted_utc = trust->value(0).toString(); trust_note = trust->value(1).toString(); }
        trust->finish();
    }
    const bool trust_conflict = published_match && !trusted_utc.isEmpty();
    if (trust_conflict)
        explanation += QStringLiteral(" You marked this content safe on %1, but it now matches a published indicator.").arg(trusted_utc);

    const auto id = stripBraces(QUuid::createUuid());
    const auto digest = sha256Text(sha256 + u'|' + rule + u'|' + info.absoluteFilePath());
    if (!runPrepared(db,
        QStringLiteral("INSERT INTO findings(id,scan_id,file_observation_id,artifact_kind,evidence_digest,evidence_grade,"
                       "verdict,indicator,indicator_tier,source,rule_id,rule_version,observed_utc,explanation) "
                       "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
        {id, scan_id_, scan_observation_id, QStringLiteral("local_file"), digest, evidence,
         verdict, indicator, tier, source, rule, version, nowUtc(), explanation},
        error))
        return false;

    *finding = {
        {QStringLiteral("id"), id},
        {QStringLiteral("path"), info.absoluteFilePath()},
        {QStringLiteral("rule"), rule},
        {QStringLiteral("evidence"), evidence},
        {QStringLiteral("verdict"), verdict},
        {QStringLiteral("explanation"), explanation},
        {QStringLiteral("sha256"), sha256},
        {QStringLiteral("tier"), tier},
        {QStringLiteral("artifactKind"), QStringLiteral("local_file")},
        {QStringLiteral("ignored"), false},
        {QStringLiteral("trusted"), !trusted_utc.isEmpty() && !published_match},
        {QStringLiteral("trustedUtc"), trusted_utc},
        {QStringLiteral("trustNote"), trust_note},
        {QStringLiteral("trustConflict"), trust_conflict}
    };
    return true;
}

bool FileScanWorker::persistStatistics(QSqlDatabase& db, const ScanStatistics& stats, QString* error) {
    QSqlQuery query(db);
    if (!execPrepared(query, QStringLiteral("DELETE FROM extension_statistics WHERE scan_id=?"), {scan_id_}, error))
        return false;
    for (const auto& [extension, counters] : stats.extensions()) {
        if (!execPrepared(query,
            QStringLiteral("INSERT INTO extension_statistics(scan_id,extension,discovered,completed,skipped,failed,hashed,bytes_read) "
                           "VALUES(?,?,?,?,?,?,?,?)"),
            {scan_id_, QString::fromStdString(extension), QVariant::fromValue(counters.discovered),
             QVariant::fromValue(counters.completed), QVariant::fromValue(counters.skipped),
             QVariant::fromValue(counters.failed), QVariant::fromValue(counters.hashed),
             QVariant::fromValue(counters.bytes_read)}, error))
            return false;
    }
    return true;
}

bool FileScanWorker::finishScan(QSqlDatabase& db, QStringView state, QString* error) {
    QSqlQuery query(db);
    return execPrepared(query, QStringLiteral("UPDATE scans SET state=?, finished_utc=? WHERE id=?"),
                        {state.toString(), nowUtc(), scan_id_}, error);
}

QVariantMap FileScanWorker::totalsMap(const ScanStatistics& stats) const {
    const auto& totals = stats.totals();
    return {
        {QStringLiteral("discovered"), QVariant::fromValue(totals.discovered)},
        {QStringLiteral("completed"), QVariant::fromValue(totals.completed)},
        {QStringLiteral("skipped"), QVariant::fromValue(totals.skipped)},
        {QStringLiteral("failed"), QVariant::fromValue(totals.failed)},
        {QStringLiteral("hashed"), QVariant::fromValue(totals.hashed)},
        {QStringLiteral("bytesRead"), QVariant::fromValue(totals.bytes_read)}
    };
}

QVariantList FileScanWorker::extensionRows(const ScanStatistics& stats) const {
    QVariantList rows;
    for (const auto& [extension, counters] : stats.extensions()) {
        rows.append(QVariantMap{
            {QStringLiteral("extension"), QString::fromStdString(extension)},
            {QStringLiteral("discovered"), QVariant::fromValue(counters.discovered)},
            {QStringLiteral("completed"), QVariant::fromValue(counters.completed)},
            {QStringLiteral("skipped"), QVariant::fromValue(counters.skipped)},
            {QStringLiteral("failed"), QVariant::fromValue(counters.failed)},
            {QStringLiteral("hashed"), QVariant::fromValue(counters.hashed)},
            {QStringLiteral("bytesRead"), QVariant::fromValue(counters.bytes_read)}
        });
    }
    return rows;
}

ScanController::ScanController(bool storage_ready, QString database_path, QObject* parent)
    : QObject(parent), storage_ready_(storage_ready), database_path_(std::move(database_path)),
      investigation_(storage_ready_, database_path_, this), response_(storage_ready_, database_path_, this),
      ui_(storage_ready_, &observation_model_, &finding_model_, &investigation_, this),
      jobs_(storage_ready_, database_path_, this, &investigation_, &response_, this),
      elevation_(storage_ready_, this),
      notifications_(storage_ready_, database_path_, this), storage_(this),
      duplicates_(storage_ready_ ? database_path_ : QString(), &ui_, this),
      cleanup_(storage_ready_ ? QFileInfo(database_path_).absolutePath() : QString(), &elevation_, this),
      dependencies_(this), leftovers_(this),
      packages_(storage_ready_ ? database_path_ : QString(), this),
      removal_(storage_ready_, storage_ready_ ? database_path_ : QString(), storage_ready_ ? QFileInfo(database_path_).absolutePath() : QString(), this),
      schedule_jobs_(&jobs_, this), schedules_(storage_ready_, database_path_, nullptr, &schedule_jobs_, this),
      startup_(makeRunKeyBackend(), QCoreApplication::applicationFilePath(), this),
      watch_(storage_ready_, storage_ready_ ? database_path_ : QString(), this),
      maintenance_(storage_ready_, storage_ready_ ? database_path_ : QString(), elevation_.elevated(), this),
      backup_(elevation_.elevated(), this) {
    removal_.setSources(&storage_, &duplicates_, &cleanup_, &dependencies_, &leftovers_);
    if (storage_ready_) leftovers_.setDatabase(database_path_);
    // Removal results: counts only, never paths.
    connect(&removal_, &RemovalController::finished, this, [this](const QString& page, int removed, int skipped, int failed) {
        notifications_.post(NoticeKind::action_finished, failed ? NoticeSeverity::warning : NoticeSeverity::info, tr("Removal finished"),
                            tr("%1 removed, %2 skipped, %3 failed.").arg(removed).arg(skipped).arg(failed), page);
    });
    connect(&packages_, &PackageController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Package scan finished") : tr("Package scan partly finished"), summary,
                            QStringLiteral("PackagesPage"));
    });
    // Package findings are saved before they arrive here; they join the live findings like file-scan findings.
    connect(&packages_, &PackageController::findingsReady, this, [this](const QVariantList& rows) {
        for (const auto& item : rows) {
            const auto finding = item.toMap();
            finding_model_.appendFinding(finding);
            if (finding.value(QStringLiteral("trusted")).toBool()) continue;
            ++finding_count_;
        }
        emit findingCountChanged();
        investigation_.reloadHistory();
    });
    connect(&leftovers_, &LeftoverController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Leftover search finished") : tr("Leftover search partly finished"), summary,
                            QStringLiteral("LeftoversPage"));
    });
    connect(&dependencies_, &DependencyController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Dependency folder search finished") : tr("Dependency folder search partly finished"), summary,
                            QStringLiteral("DependenciesPage"));
    });
    connect(&cleanup_, &CleanupController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Storage & cache scan finished") : tr("Storage & cache scan partly finished"), summary,
                            QStringLiteral("CleanupPage"));
    });
    connect(&storage_, &StorageController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Storage usage measured") : tr("Storage usage partly measured"), summary,
                            QStringLiteral("StoragePage"));
    });
    connect(&duplicates_, &DuplicateController::finished, this, [this](bool complete, const QString& summary) {
        notifications_.post(NoticeKind::scan_finished, complete ? NoticeSeverity::info : NoticeSeverity::warning,
                            complete ? tr("Duplicate search finished") : tr("Duplicate search partly finished"), summary,
                            QStringLiteral("DuplicatesPage"));
    });
    // System health checks (M22): started only by a click; the notice carries the tool's result text, never a path.
    connect(&maintenance_, &MaintenanceController::finished, this, [this](const QString& title, int outcome, const QString& summary) {
        const auto kind = static_cast<zeroday::maintenance::Outcome>(outcome);
        const bool good = kind == zeroday::maintenance::Outcome::no_problems_reported || kind == zeroday::maintenance::Outcome::repairs_reported ||
                          kind == zeroday::maintenance::Outcome::scheduled_at_restart;
        const bool failed = kind == zeroday::maintenance::Outcome::failed || kind == zeroday::maintenance::Outcome::not_started;
        notifications_.post(failed ? NoticeKind::check_failed : NoticeKind::scan_finished,
                            good || kind == zeroday::maintenance::Outcome::inconclusive ? NoticeSeverity::info : NoticeSeverity::warning,
                            tr("%1 finished").arg(title), summary, QStringLiteral("SystemHealthPage"));
    });
    progress_timer_.setInterval(250);
    connect(&progress_timer_, &QTimer::timeout, this, &ScanController::progressChanged);
    if (storage_ready_) dark_theme_ = QSettings().value("appearance/dark", true).toBool();
    connect(&investigation_, &InvestigationController::reportChanged, this, [this] {
        const auto report = investigation_.report();
        for (const auto& item : report.value("findings").toList()) {
            const auto finding = item.toMap();
            const bool updated = finding_model_.markIgnored(finding.value("id").toString(), finding.value("ignored").toBool());
            Q_UNUSED(updated);
        }
        if (report.value("module") != "network") return;
        QList<QVariantMap> rows;
        for (const auto& entry : report.value("observations").toList()) rows.append(entry.toMap());
        network_model_.replaceRows(rows); network_count_ = rows.size(); emit networkCountChanged();
    });
    connect(&investigation_, &InvestigationController::dispositionChanged, this, [this](const QString& id, bool ignored) {
        const bool updated = finding_model_.markIgnored(id, ignored); Q_UNUSED(updated);
    });
    // Scheduled runs that were skipped or could not start: names and counts only, never paths.
    connect(&schedules_, &ScheduleController::eventRaised, this, [this](const QString& title, const QString& body, bool warning) {
        notifications_.post(NoticeKind::check_failed, warning ? NoticeSeverity::warning : NoticeSeverity::info, title, body,
                            QStringLiteral("SchedulesPage"));
    });
    if (storage_ready_) schedules_.start();
    // Watched folders (M21): findings from read-only checks of new files join the live findings; events are counts only.
    connect(&watch_, &WatchController::findingsReady, this, [this](const QVariantList& rows) {
        for (const auto& item : rows) {
            const auto finding = item.toMap();
            finding_model_.appendFinding(finding);
            if (finding.value(QStringLiteral("trusted")).toBool()) continue;
            ++finding_count_;
        }
        emit findingCountChanged();
        investigation_.reloadHistory();
    });
    connect(&watch_, &WatchController::eventRaised, this, [this](NoticeKind kind, NoticeSeverity severity, const QString& title, const QString& body) {
        const bool findings = kind == NoticeKind::findings || kind == NoticeKind::known_malicious;
        notifications_.post(kind, severity, title, body, findings ? QStringLiteral("FindingsPage") : QStringLiteral("WatchedFoldersPage"));
    });
    // A manual scan or queued job comes first: watched-folder checks wait and the queue keeps its bounds.
    watch_.setBusyProbe([this] { return running_ || scan_thread_ || jobs_.active(); });
    if (storage_ready_) watch_.start();
    // Notifications (PLAN.md §13): counts only, never file paths.
    connect(&jobs_, &JobRunner::batchFinished, this, [this](const QString& label, const QString& summary) {
        Q_UNUSED(label);
        notifications_.post(NoticeKind::scan_finished, NoticeSeverity::info, tr("Scan finished"), summary,
                            QStringLiteral("ScanCenterPage"));
    });
    connect(&jobs_, &JobRunner::checkFailed, this, [this](const QString& name) {
        notifications_.post(NoticeKind::check_failed, NoticeSeverity::warning, tr("A check could not finish"),
                            tr("%1 did not complete. Open the Scan center for the reason.").arg(name), QStringLiteral("ScanCenterPage"));
    });
    connect(&investigation_, &InvestigationController::operationFinished, this, [this](const QString&, const QString&, const QString&) {
        quint64 review = 0, malicious = 0;
        for (const auto& value : investigation_.report().value(QStringLiteral("findings")).toList()) {
            ++review;
            malicious += value.toMap().value(QStringLiteral("verdict")).toString() == QStringLiteral("known_malicious");
        }
        notifyScanFindings(review, malicious);
    });
    connect(&response_, &ResponseController::operationFinished, this, [this](bool ok, const QString&) {
        notifications_.post(NoticeKind::action_finished, ok ? NoticeSeverity::info : NoticeSeverity::warning,
                            ok ? tr("File action finished") : tr("File action did not complete"),
                            tr("Open Quarantine to see the result and the action log."), QStringLiteral("QuarantinePage"));
    });
    connect(&investigation_, &InvestigationController::trustStateChanged, this,
            [this](const QString& sha256, bool trusted, const QString& trusted_utc, const QString& note) {
        const int delta = finding_model_.markTrusted(sha256, trusted, trusted_utc, note);
        const auto adjusted = static_cast<qlonglong>(finding_count_) - delta;
        finding_count_ = static_cast<qulonglong>(adjusted < 0 ? 0 : adjusted);
        if (delta) emit findingCountChanged();
    });
    setStatus(storage_ready_ ? QStringLiteral("Choose a folder to start a read-only inventory scan")
                             : QStringLiteral("Local database is unavailable; scanning is disabled"));
}

ScanController::~ScanController() {
    if (worker_) worker_->requestCancel();
    stopWorkerThread();
}

void ScanController::setRootFromUrl(const QUrl& url) {
    if (running_) return;
    const auto path = url.isEmpty() ? QString{} : QDir::cleanPath(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (path == selected_root_) return;
    selected_root_ = path;
    emit selectedRootChanged();
    if (!running_) {
        setStatus(selected_root_.isEmpty() ? QStringLiteral("Choose a folder to start a read-only inventory scan")
                                           : QStringLiteral("Ready to scan selected folder"));
    }
}

void ScanController::startScan() {
    if (running_ || scan_thread_ || response_.busy() || investigation_.busy()) return;
    if (!storage_ready_) {
        setStatus(QStringLiteral("Local database is unavailable; scanning is disabled"));
        return;
    }
    QFileInfo root(selected_root_);
    if (selected_root_.isEmpty() || !root.exists() || !root.isDir() || !localPathProblem(selected_root_).isEmpty()) {
        setStatus(QStringLiteral("Choose a valid local folder first"));
        return;
    }

    resetMetrics();
    scan_review_findings_ = 0;
    scan_known_malicious_ = 0;
    paused_ = false; paused_ms_ = 0; pause_start_ms_ = 0; finished_ms_ = 0; elapsed_.start();
    scan_id_ = stripBraces(QUuid::createUuid());
    emit scanIdChanged();
    auto* thread = new QThread(this);
    auto* worker = new FileScanWorker(database_path_, scan_id_, root.absoluteFilePath());
    worker->setReuseHashes(ui_.reuseHashes() && !next_full_hash_);
    worker->setMaxHashWorkers(static_cast<unsigned>(std::max(0, ui_.maxHashWorkers())));
    scan_thread_ = thread;
    worker_ = worker;
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &FileScanWorker::run);
    connect(worker, &FileScanWorker::statusChanged, this, &ScanController::setStatus);
    connect(worker, &FileScanWorker::currentPathChanged, this, [this](const QString& path) {
        if (current_path_ == path) return;
        current_path_ = path;
        emit currentPathChanged();
    });
    connect(worker, &FileScanWorker::totalsChanged, this, [this](const QVariantMap& totals, const QVariantList& extension_rows) {
        totals_.discovered = valueAsU64(totals, QStringLiteral("discovered"));
        totals_.completed = valueAsU64(totals, QStringLiteral("completed"));
        totals_.skipped = valueAsU64(totals, QStringLiteral("skipped"));
        totals_.failed = valueAsU64(totals, QStringLiteral("failed"));
        totals_.hashed = valueAsU64(totals, QStringLiteral("hashed"));
        totals_.bytes_read = valueAsU64(totals, QStringLiteral("bytesRead"));
        extension_model_.replaceFromVariant(extension_rows);
        emit metricsChanged();
    });
    connect(worker, &FileScanWorker::observationReady, &observation_model_, &FileObservationModel::appendObservation);
    connect(worker, &FileScanWorker::findingReady, this, [this](const QVariantMap& finding) {
        auto tagged = finding;
        tagged[QStringLiteral("scanId")] = scan_id_;
        finding_model_.appendFinding(tagged);
        if (finding.value(QStringLiteral("trusted")).toBool()) return;
        ++finding_count_;
        ++scan_review_findings_;
        if (finding.value(QStringLiteral("verdict")).toString() == QStringLiteral("known_malicious")) ++scan_known_malicious_;
        emit findingCountChanged();
    });
    connect(worker, &FileScanWorker::finished, worker, &QObject::deleteLater);
    connect(worker, &FileScanWorker::finished, thread, &QThread::quit);
    connect(worker, &FileScanWorker::finished, this, [this, thread, worker](bool cancelled, bool failed, const QString& message) {
        Q_UNUSED(thread);
        Q_UNUSED(worker);
        setStatus(message);
        investigation_.reloadHistory();
        worker_ = nullptr;
        setRunning(false);
        notifyScanFindings(scan_review_findings_, scan_known_malicious_);
        emit scanFinished(cancelled, failed, message);
    });
    connect(thread, &QThread::finished, this, [this, thread] { if (scan_thread_ == thread) scan_thread_ = nullptr; });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    setRunning(true);
    progress_timer_.start();
    if (ui_.startPaused()) setPaused(true);
    setStatus(QStringLiteral("Starting scan"));
    thread->start();
}

bool ScanController::startScanAt(const QString& root, bool full_hash) {
    if (running_ || scan_thread_) return false;
    setRootFromUrl(QUrl::fromLocalFile(root));
    next_full_hash_ = full_hash;
    startScan();
    next_full_hash_ = false;
    return running_;
}

void ScanController::notifyScanFindings(quint64 review, quint64 malicious) {
    if (malicious > 0)
        notifications_.post(NoticeKind::known_malicious, NoticeSeverity::high, tr("Published indicator match"),
                            tr("%1 item(s) match published spyware indicators. Review them now.").arg(malicious),
                            QStringLiteral("FindingsPage"));
    else if (review > 0)
        notifications_.post(NoticeKind::findings, NoticeSeverity::warning, tr("Items need review"),
                            tr("%1 item(s) need review. A finding is a prompt to check, not proof of compromise.").arg(review),
                            QStringLiteral("FindingsPage"));
}

void ScanController::requestShutdown() {
    if (worker_) worker_->requestCancel();
    if (running_) setPaused(false);
    jobs_.cancelAll();
    investigation_.cancel();
    storage_.cancel();
    duplicates_.cancel();
    cleanup_.cancel();
    dependencies_.cancel();
    leftovers_.cancel();
    packages_.cancel();
    removal_.cancel();
    if (!maintenance_.repairRunning()) maintenance_.cancel();
}

void ScanController::cancelScan() {
    if (!running_ || !worker_) return;
    worker_->requestCancel();
    setPaused(false);
    setStatus(QStringLiteral("Cancelling after the current file operation"));
}

void FileScanWorker::requestPause(bool paused) {
    { std::lock_guard lock(pause_mutex_); pause_requested_ = paused; }
    pause_condition_.notify_all();
}
void FileScanWorker::waitWhilePaused() {
    std::unique_lock lock(pause_mutex_);
    pause_condition_.wait(lock, [this] { return !pause_requested_ || cancel_requested_.load(); });
}
double ScanController::elapsedSeconds() const {
    return double(running_ && elapsed_.isValid() ? elapsed_.elapsed() : finished_ms_) / 1000.0;
}
double ScanController::filesPerSecond() const {
    const double active = elapsedSeconds() - double(paused_ms_ + (paused_ ? elapsed_.elapsed() - pause_start_ms_ : 0)) / 1000.0;
    return active > 0 ? double(totals_.completed + totals_.failed + totals_.skipped) / active : 0;
}
void ScanController::setPaused(bool value) {
    if (!running_ || !worker_ || paused_ == value) return;
    paused_ = value;
    if (value) pause_start_ms_ = elapsed_.elapsed();
    else paused_ms_ += elapsed_.elapsed() - pause_start_ms_;
    worker_->requestPause(value);
    emit progressChanged();
}

void ScanController::setDarkTheme(bool value) {
    if (dark_theme_ == value) return;
    dark_theme_ = value;
    if (storage_ready_) QSettings().setValue("appearance/dark", value);
    emit themeChanged();
}
void ScanController::ignoreFinding(const QString& finding_id, bool ignored) {
    if (finding_id.isEmpty()) return;
    const auto connection_name = QStringLiteral("ignore-%1").arg(stripBraces(QUuid::createUuid()));
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    db.setDatabaseName(database_path_);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    QString error;
    if (db.open()) {
        QSqlQuery query(db);
        query.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
        if (ignored) execPrepared(query,
            QStringLiteral("INSERT INTO ignore_rules(id,scope,finding_id,created_utc,reason) VALUES(?,?,?,?,?)"),
            {stripBraces(QUuid::createUuid()), QStringLiteral("finding"), finding_id, nowUtc(),
             QStringLiteral("Ignored from review UI")}, &error);
        else execPrepared(query, "UPDATE ignore_rules SET revoked_utc=? WHERE finding_id=? AND revoked_utc IS NULL", {nowUtc(), finding_id}, &error);
    } else {
        error = db.lastError().text();
    }
    closeAndRemove(db, connection_name);
    if (error.isEmpty() && finding_model_.markIgnored(finding_id, ignored)) setStatus(ignored ? "Finding ignored; evidence preserved" : "Ignore revoked; evidence preserved");
    if (!error.isEmpty()) setStatus(QStringLiteral("Could not ignore finding: ") + error);
}

void ScanController::refreshNetworkSnapshot() {
    investigation_.scanNetwork();
}

void ScanController::setStatus(QString status) {
    if (status_ == status) return;
    status_ = std::move(status);
    emit statusChanged();
}

void ScanController::setRunning(bool running) {
    if (running_ == running) return;
    if (!running) {
        if (paused_) { paused_ms_ += elapsed_.elapsed() - pause_start_ms_; paused_ = false; }
        finished_ms_ = elapsed_.isValid() ? elapsed_.elapsed() : 0;
        progress_timer_.stop();
        emit progressChanged();
    }
    running_ = running;
    emit runningChanged();
}

void ScanController::resetMetrics() {
    totals_ = {};
    finding_count_ = 0;
    extension_model_.clear();
    observation_model_.clear();
    finding_model_.clear();
    current_path_.clear();
    emit metricsChanged();
    emit findingCountChanged();
    emit currentPathChanged();
}

void ScanController::stopWorkerThread() {
    if (!scan_thread_) return;
    scan_thread_->quit();
    scan_thread_->wait();
    scan_thread_ = nullptr;
}

} // namespace zeroday
