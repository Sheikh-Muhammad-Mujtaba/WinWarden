#include "app/removal_controller.hpp"

#include "app/cleanup_controller.hpp"
#include "app/dependency_controller.hpp"
#include "app/duplicate_controller.hpp"
#include "app/leftover_controller.hpp"
#include "app/storage_controller.hpp"
#include "platform/cleanup_probe.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QTimer>
#include <memory>

namespace zeroday {
namespace {

QVariant big(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString native(const QString& path) { return QDir::toNativeSeparators(path); }
QString parentOf(const QString& path) { return QString::fromStdString(removal::parent_path(QDir::fromNativeSeparators(path).toStdString())); }

struct SourceInfo { const char* key; const char* page; };
constexpr SourceInfo kSources[] = {
    {"storage", "StoragePage"}, {"duplicates", "DuplicatesPage"}, {"caches", "CleanupPage"}, {"history", "CleanupPage"},
    {"logs", "CleanupPage"}, {"dependencies", "DependenciesPage"}, {"leftovers", "LeftoversPage"},
};

QString pageOf(const QString& source) {
    for (const auto& item : kSources)
        if (source == QLatin1String(item.key)) return QString::fromLatin1(item.page);
    return {};
}

QString planText(removal::Plan plan) {
    switch (plan) {
    case removal::Plan::recycle: return QObject::tr("Recycle Bin");
    case removal::Plan::delete_permanently: return QObject::tr("Delete permanently");
    case removal::Plan::backup_then_delete: return QObject::tr("Backed up, then deleted (restorable)");
    case removal::Plan::skip_no_recycle_bin: return QObject::tr("Skipped: no Recycle Bin on this drive");
    }
    return {};
}

}  // namespace

// ---- RemovalItemModel ---------------------------------------------------------------

int RemovalItemModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(items_.size()); }

removal::Plan RemovalItemModel::plan(int row) const {
    const auto& item = items_[row];
    return removal::plan_for(item.target, mode_, recycle_bin_.value(row, false));
}

QVariant RemovalItemModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= items_.size()) return {};
    const auto& item = items_[index.row()];
    switch (role) {
    case PathRole: return item.target == removal::Target::registry_key ? item.path : native(item.path);
    case LabelRole: return item.label;
    case NoteRole: return item.note;
    case BytesRole: return big(item.bytes);
    case FilesRole: return big(item.files);
    case TargetRole: return QString::fromLatin1(removal::target_name(item.target).data());
    case PlanRole: return planText(plan(index.row()));
    case RecycleBinRole: return recycle_bin_.value(index.row(), false);
    case RegistryRole: return item.target == removal::Target::registry_key;
    default: return {};
    }
}

QHash<int, QByteArray> RemovalItemModel::roleNames() const {
    return {{PathRole, "path"}, {LabelRole, "label"}, {NoteRole, "note"}, {BytesRole, "bytes"}, {FilesRole, "files"},
            {TargetRole, "target"}, {PlanRole, "plan"}, {RecycleBinRole, "recycleBin"}, {RegistryRole, "registry"}};
}

void RemovalItemModel::replace(QList<RemovalTarget> items, QList<bool> recycleBin) {
    beginResetModel();
    items_ = std::move(items);
    recycle_bin_ = std::move(recycleBin);
    endResetModel();
}

void RemovalItemModel::setMode(removal::Mode mode) {
    if (mode == mode_) return;
    mode_ = mode;
    if (!items_.isEmpty()) emit dataChanged(index(0), index(static_cast<int>(items_.size()) - 1), {PlanRole});
}

// ---- RemovalController --------------------------------------------------------------

RemovalController::RemovalController(bool ready, QString database, QString appDataFolder, QObject* parent)
    : QObject(parent), database_(std::move(database)), app_data_(std::move(appDataFolder)), ready_(ready) {
    if (!supported()) {
        status_ = tr("Removal needs local storage on Windows; it is not available in this session.");
        return;
    }
    // Recovery first: unfinished journal rows from a crash are marked, never repeated.
    QTimer::singleShot(0, this, [this] {
        if (thread_) return;
        auto* worker = QThread::create([this] {
            const auto recovered = recoverRemovalJournal(database_);
            const auto backups = registryBackups(database_);
            QMetaObject::invokeMethod(this, [this, recovered, backups] {
                backups_ = backups;
                if (!recovered.isEmpty())
                    status_ = tr("%1 removal items were interrupted when the app last closed; they are marked for review and were not repeated.")
                                  .arg(recovered.size());
                emit backupsChanged();
                emit changed();
            }, Qt::QueuedConnection);
        });
        thread_ = worker;
        connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); });
        worker->start();
    });
}

RemovalController::~RemovalController() {
    cancel_ = true;
    waitForIdle();
}

void RemovalController::waitForIdle() {
    if (thread_) thread_->wait();
    QCoreApplication::sendPostedEvents(this);
}

void RemovalController::setSources(StorageController* storage, DuplicateController* duplicates, CleanupController* cleanup,
                                   DependencyController* dependencies, LeftoverController* leftovers) {
    storage_ = storage;
    duplicates_ = duplicates;
    cleanup_ = cleanup;
    dependencies_ = dependencies;
    leftovers_ = leftovers;
}

bool RemovalController::supported() const {
#ifdef Q_OS_WIN
    return test_supported_ || (ready_ && !database_.isEmpty());
#else
    return false;
#endif
}

QString RemovalController::sourceLabel() const {
    if (source_ == QStringLiteral("storage")) return tr("Storage usage");
    if (source_ == QStringLiteral("duplicates")) return tr("Duplicates");
    if (source_ == QStringLiteral("caches")) return tr("Caches");
    if (source_ == QStringLiteral("history")) return tr("AI history");
    if (source_ == QStringLiteral("logs")) return tr("Old logs");
    if (source_ == QStringLiteral("dependencies")) return tr("node_modules");
    if (source_ == QStringLiteral("leftovers")) return tr("Leftovers");
    return source_;
}

qulonglong RemovalController::totalBytes() const {
    qulonglong total = 0;
    for (const auto& item : model_.items()) total += item.bytes;
    return total;
}

int RemovalController::registryCount() const {
    int count = 0;
    for (const auto& item : model_.items()) count += item.target == removal::Target::registry_key;
    return count;
}

int RemovalController::folderCount() const {
    int count = 0;
    for (const auto& item : model_.items()) count += item.target == removal::Target::folder_tree || item.target == removal::Target::folder_contents;
    return count;
}

int RemovalController::noRecycleBinCount() const {
    int count = 0;
    for (int row = 0; row < model_.rowCount(); ++row)
        count += model_.items()[row].target != removal::Target::registry_key && !model_.data(model_.index(row), RemovalItemModel::RecycleBinRole).toBool();
    return count;
}

int RemovalController::skippedInMode() const {
    int count = 0;
    for (int row = 0; row < model_.rowCount(); ++row) count += !removal::runs(model_.plan(row));
    return count;
}

void RemovalController::setPermanent(bool value) {
    const auto mode = value ? removal::Mode::permanent : removal::Mode::recycle_bin;
    if (mode == mode_ || busy()) return;
    mode_ = mode;
    acknowledged_ = false;  // a new choice needs a new acknowledgement
    model_.setMode(mode_);
    emit requestChanged();
}

void RemovalController::setAcknowledged(bool value) {
    if (value == acknowledged_ || busy()) return;
    acknowledged_ = value;
    emit requestChanged();
}

bool RemovalController::canConfirm() const {
    if (!supported() || busy() || phase_ != QStringLiteral("review")) return false;
    const auto items = static_cast<std::size_t>(count());
    const auto runnable = items - static_cast<std::size_t>(skippedInMode());
    return removal::confirm_gate({items, runnable, mode_, acknowledged_}) == removal::Gate::ready;
}

QString RemovalController::gateText() const {
    const auto items = static_cast<std::size_t>(count());
    const auto gate = removal::confirm_gate({items, items - static_cast<std::size_t>(skippedInMode()), mode_, acknowledged_});
    return gate == removal::Gate::ready ? QString() : tr(removal::gate_text(gate).data());
}

void RemovalController::setRequest(const QString& source, QList<RemovalTarget> items, QStringList notes) {
    QList<bool> bins;
    for (const auto& item : items) bins.append(item.target != removal::Target::registry_key && volumeHasRecycleBin(item.path));
    if (test_adjust_) {
        RemovalOptions probe;
        test_adjust_(probe);
        if (probe.hasRecycleBin)
            for (qsizetype i = 0; i < items.size(); ++i) bins[i] = items[i].target != removal::Target::registry_key && probe.hasRecycleBin(items[i].path);
    }
    source_ = source;
    notes_ = std::move(notes);
    mode_ = removal::Mode::recycle_bin;
    acknowledged_ = false;
    model_.setMode(mode_);
    model_.replace(std::move(items), std::move(bins));
    results_.clear();
    summary_.clear();
    progress_done_ = 0;
    current_path_.clear();
    phase_ = QStringLiteral("review");
    emit requestChanged();
    emit progressChanged();
    emit changed();
}

void RemovalController::adoptRequest(const QString& source, QList<RemovalTarget> items, QStringList notes) {
    setRequest(source, std::move(items), std::move(notes));
}

QList<RemovalTarget> RemovalController::collect(const QString& source, QStringList& notes) {
    QList<RemovalTarget> items;
    const auto protectedRoots = defaultProtectedRoots();
    const auto isSystem = [&protectedRoots](const QString& path) {
        const auto p = QDir::fromNativeSeparators(path).toStdString();
        for (const auto& root : protectedRoots)
            if (removal::within_root(p, root.toStdString())) return true;
        return false;
    };
    if (source == QStringLiteral("storage") && storage_) {
        for (const auto& pick : storage_->picks()) {
            RemovalTarget t;
            t.source = removal::Source::storage_usage;
            t.target = removal::Target::file;
            t.path = pick.path;
            t.root = storage_->root().isEmpty() ? parentOf(pick.path) : storage_->root();
            t.bytes = pick.bytes;
            t.files = 1;
            t.modifiedMs = pick.modifiedSecs * 1000;
            t.label = tr("Picked in Storage usage");
            items.append(t);
        }
    } else if (source == QStringLiteral("duplicates") && duplicates_) {
        for (const auto& copy : duplicates_->model().markedCopies()) {
            RemovalTarget t;
            t.source = removal::Source::duplicates;
            t.target = removal::Target::file;
            t.path = copy.path;
            t.root = parentOf(copy.path);
            t.bytes = copy.size;
            t.files = 1;
            t.modifiedMs = copy.modifiedMs;
            t.sha256 = copy.sha256;
            t.keptPath = copy.keptPath;
            t.label = tr("Duplicate copy");
            t.note = tr("Kept copy: %1 (compared byte for byte first)").arg(native(copy.keptPath));
            items.append(t);
        }
    } else if (source == QStringLiteral("caches") && cleanup_) {
        const auto nowSecs = QDateTime::currentSecsSinceEpoch();
        for (const auto& rule : cleanup_->ruleModel().selectedRules()) {
            if (rule.rule.source != cleanup::Source::folder) {
                notes << tr("%1: emptying the Recycle Bin is not part of this version; use File Explorer.").arg(QString::fromStdString(rule.rule.app));
                continue;
            }
            for (qsizetype i = 0; i < rule.roots.size(); ++i) {
                RemovalTarget t;
                t.source = removal::Source::cleanup_cache;
                t.target = removal::Target::folder_contents;
                t.path = rule.roots[i];
                t.root = rule.roots[i];
                t.bytes = i == 0 ? rule.bytes : 0;
                t.files = i == 0 ? rule.files : 0;
                t.rule = rule.rule;
                t.nowSecs = nowSecs;
                t.systemLocation = isSystem(rule.roots[i]);
                t.label = QString::fromStdString(rule.rule.app);
                t.note = tr("Files at least %1 days old that match the catalog rule; the folder, sub-folders, links, settings and newer files stay.")
                             .arg(rule.rule.min_age_days);
                if (rule.roots.size() > 1 && i == 0) t.note += tr(" The size covers all %1 folders of this rule.").arg(rule.roots.size());
                items.append(t);
            }
        }
    } else if ((source == QStringLiteral("history") || source == QStringLiteral("logs")) && cleanup_) {
        const bool history = source == QStringLiteral("history");
        const auto& rules = cleanup_->ruleModel().results();
        const auto selected = history ? cleanup_->historyModel().selectedItems() : cleanup_->logModel().selectedItems();
        int unmatched = 0;
        for (const auto& item : selected) {
            QString root;
            for (const auto& rule : rules) {
                if (QString::fromStdString(rule.rule.id) != item.ruleId) continue;
                for (const auto& candidate : rule.roots)
                    if (removal::within_root(QDir::fromNativeSeparators(item.path).toStdString(), QDir::fromNativeSeparators(candidate).toStdString()))
                        root = candidate;
            }
            if (root.isEmpty()) { ++unmatched; continue; }
            RemovalTarget t;
            t.source = history ? removal::Source::ai_history : removal::Source::old_logs;
            t.target = removal::Target::file;
            t.path = item.path;
            t.root = root;
            t.bytes = item.size;
            t.files = 1;
            t.modifiedMs = item.modifiedMs;
            t.systemLocation = isSystem(root);
            t.label = item.app;
            if (!history) t.note = tr("Skipped if a program is still writing it.");
            items.append(t);
        }
        if (unmatched) notes << tr("%1 selected items no longer belong to a catalog folder and were left out.").arg(unmatched);
    } else if (source == QStringLiteral("dependencies") && dependencies_) {
        for (const auto& folder : dependencies_->model().selectedFolders()) {
            RemovalTarget t;
            t.source = removal::Source::dependency_folder;
            t.target = removal::Target::folder_tree;
            t.path = folder.path;
            t.root = folder.path;
            t.bytes = folder.bytes;
            t.files = folder.files;
            t.label = QString::fromLatin1(deps::kind_folder(folder.kind).data());
            t.note = tr("Re-created by %1.").arg(QString::fromLatin1(deps::kind_regenerated_by(folder.kind).data()));
            if (folder.manager == deps::Manager::pnpm || folder.hardLinkNames || folder.sharedFiles)
                t.note += tr(" Files are hard links (pnpm store), so less space may be freed.");
            if (folder.linksSkipped) t.note += tr(" %1 links inside are removed as links, never followed.").arg(folder.linksSkipped);
            items.append(t);
        }
        if (!items.isEmpty())
            notes << tr("Very large folders can be slow to move or exceed the Recycle Bin's size limit; permanent delete is suggested for node_modules.");
    } else if (source == QStringLiteral("leftovers") && leftovers_) {
        int startup = 0;
        for (const auto& item : leftovers_->model().selectedItems()) {
            RemovalTarget t;
            t.leftoverKind = item.kind;
            t.leftoverName = item.name;
            t.path = item.path;
            t.root = item.path;
            t.label = item.location;
            switch (item.kind) {
            case leftovers::Kind::run_entry: ++startup; continue;
            case leftovers::Kind::folder:
                t.source = removal::Source::leftover_folder;
                t.target = removal::Target::folder_tree;
                t.bytes = item.bytes;
                t.files = item.files;
                t.systemLocation = isSystem(item.path);
                t.note = tr("Checked again first: still not used by an installed app, service, startup entry or running program.");
                break;
            case leftovers::Kind::registry_key:
            case leftovers::Kind::uninstall_entry:
                t.source = removal::Source::leftover_registry;
                t.target = removal::Target::registry_key;
                t.note = tr("Exported to a verified backup first; restore it from the Leftovers page.");
                break;
            }
            items.append(t);
        }
        if (startup) notes << tr("%1 startup entries were left out: they are registry values, which this version does not remove.").arg(startup);
    }
    return items;
}

bool RemovalController::prepare(const QString& source) {
    if (!supported()) { emit changed(); return false; }
    if (busy()) { status_ = tr("Another removal is still running."); emit changed(); return false; }
    if (pageOf(source).isEmpty()) { status_ = tr("This page cannot remove items."); emit changed(); return false; }
    QStringList notes;
    auto items = collect(source, notes);
    if (items.isEmpty()) {
        status_ = notes.isEmpty() ? tr("Nothing is marked for removal.") : notes.join(QLatin1Char(' '));
        emit changed();
        return false;
    }
    setRequest(source, std::move(items), std::move(notes));
    return true;
}

void RemovalController::dismiss() {
    if (busy()) return;
    phase_ = QStringLiteral("idle");
    model_.replace({}, {});
    acknowledged_ = false;
    mode_ = removal::Mode::recycle_bin;
    model_.setMode(mode_);
    emit requestChanged();
    emit changed();
}

RemovalOptions RemovalController::options() const {
    RemovalOptions o;
    o.database = database_;
    o.backupFolder = QDir(app_data_).filePath(QStringLiteral("registry-backups"));
    o.protectedRoots = defaultProtectedRoots();
    o.neverInside = {QCoreApplication::applicationDirPath(), database_, database_ + QStringLiteral("-wal"), database_ + QStringLiteral("-shm"),
                     database_ + QStringLiteral("-journal"), QDir(app_data_).filePath(QStringLiteral("quarantine")), o.backupFolder};
    if (cleanup_ && !cleanup_->currentLog().isEmpty()) o.neverInside << cleanup_->currentLog();
    o.neverContain = QStringList{QDir::homePath(), app_data_} + o.protectedRoots;
    o.runningProcesses = [] { return runningProcessNames(); };
    if (test_adjust_) test_adjust_(o);
    return o;
}

bool RemovalController::confirm() {
    if (!canConfirm() || database_.isEmpty()) return false;
    const auto items = model_.items();
    const auto mode = mode_;
    const auto source = source_;
    auto opts = options();
    bool needsLeftovers = false;
    for (const auto& item : items)
        needsLeftovers |= item.source == removal::Source::leftover_folder || item.source == removal::Source::leftover_registry;
    cancel_ = false;
    phase_ = QStringLiteral("running");
    progress_done_ = 0;
    current_path_.clear();
    status_ = tr("Removing %1 items, one at a time…").arg(items.size());
    emit requestChanged();
    emit progressChanged();
    emit changed();
    const auto env = leftover_env_;
    auto* worker = QThread::create([this, items, mode, source, opts, needsLeftovers, env]() mutable {
        if (needsLeftovers) {
            auto recheck = std::make_shared<LeftoverRecheck>(prepareLeftoverRecheck(env ? *env : systemLeftoverEnvironment()));
            opts.recheck = [recheck](const RemovalTarget& t) {
                const bool leftover = t.source == removal::Source::leftover_folder || t.source == removal::Source::leftover_registry;
                return leftover ? leftoverRecheckProblem(*recheck, t.leftoverKind, t.leftoverName, t.path) : QString();
            };
        }
        // One journal batch per source, in the order the popup listed them.
        QList<removal::Source> order;
        for (const auto& item : items) if (!order.contains(item.source)) order.append(item.source);
        QVariantList rows;
        removal::Tally tally;
        QString error;
        bool cancelled = false;
        int offset = 0;
        for (const auto group : order) {
            QList<RemovalTarget> part;
            for (const auto& item : items) if (item.source == group) part.append(item);
            const auto base = offset;
            const auto batch = runRemovalBatch(opts, group, mode, part, cancel_, [this, base](int index, int, const QString& path) {
                QMetaObject::invokeMethod(this, [this, index, base, path] {
                    progress_done_ = base + index;
                    current_path_ = path;
                    emit progressChanged();
                }, Qt::QueuedConnection);
            });
            for (qsizetype i = 0; i < part.size(); ++i) {
                const auto& item = part[i];
                const bool done = i < batch.results.size();
                const auto outcome = done ? batch.results[i].outcome : removal::Outcome::skipped;
                rows.append(QVariantMap{{"path", item.target == removal::Target::registry_key ? item.path : native(item.path)},
                                        {"label", item.label}, {"outcome", QString::fromLatin1(removal::outcome_name(outcome).data())},
                                        {"reason", done ? batch.results[i].reason : tr("Not attempted")},
                                        {"bytes", big(done ? batch.results[i].bytes : 0)}});
                tally.add(outcome, done ? batch.results[i].bytes : 0);
            }
            cancelled |= batch.cancelled;
            offset += static_cast<int>(part.size());
            if (!batch.error.isEmpty()) { error = batch.error; break; }
        }
        const auto backups = registryBackups(opts.database);
        QMetaObject::invokeMethod(this, [this, rows, tally, error, cancelled, backups, source] {
            results_ = rows;
            summary_ = {{"removed", static_cast<int>(tally.removed)}, {"partial", static_cast<int>(tally.partial)},
                        {"skipped", static_cast<int>(tally.skipped)}, {"failed", static_cast<int>(tally.failed)},
                        {"bytes", big(tally.bytes_removed)}, {"cancelled", cancelled}, {"error", error}};
            backups_ = backups;
            progress_done_ = static_cast<int>(rows.size());
            current_path_.clear();
            phase_ = QStringLiteral("done");
            last_source_ = source;
            status_ = error.isEmpty()
                ? tr("%1 removed, %2 partly removed, %3 skipped, %4 failed.").arg(tally.removed).arg(tally.partial).arg(tally.skipped).arg(tally.failed)
                : error;
            clearSourceMarks(source);
            emit progressChanged();
            emit backupsChanged();
            emit changed();
            emit finished(pageOf(source), static_cast<int>(tally.removed + tally.partial), static_cast<int>(tally.skipped), static_cast<int>(tally.failed));
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit requestChanged(); emit changed(); });
    worker->start(QThread::LowPriority);
    return true;
}

void RemovalController::clearSourceMarks(const QString& source) {
    if (source == QStringLiteral("storage") && storage_) storage_->clearPicks();
    if (source == QStringLiteral("duplicates") && duplicates_) duplicates_->clearSelection();
    if (source == QStringLiteral("caches") && cleanup_) cleanup_->ruleModel().clearSelection();
    if (source == QStringLiteral("history") && cleanup_) cleanup_->historyModel().clearSelection();
    if (source == QStringLiteral("logs") && cleanup_) cleanup_->logModel().clearSelection();
    if (source == QStringLiteral("dependencies") && dependencies_) dependencies_->model().clearSelection();
    if (source == QStringLiteral("leftovers") && leftovers_) leftovers_->model().clearSelection();
}

bool RemovalController::restore(const QString& actionId) {
    if (!supported() || busy()) return false;
    const auto opts = options();
    status_ = tr("Restoring the registry key from its backup…");
    emit changed();
    auto* worker = QThread::create([this, opts, actionId] {
        const auto outcome = restoreRegistryAction(opts, actionId);
        const auto backups = registryBackups(opts.database);
        QMetaObject::invokeMethod(this, [this, outcome, backups] {
            backups_ = backups;
            status_ = outcome.reason;
            emit backupsChanged();
            emit changed();
            emit restoreFinished(outcome.outcome == removal::Outcome::removed, outcome.reason);
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); });
    worker->start();
    return true;
}

void RemovalController::refreshBackups() {
    if (!supported()) return;
    backups_ = registryBackups(database_);
    emit backupsChanged();
}

}  // namespace zeroday
