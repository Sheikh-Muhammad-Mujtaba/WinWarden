#include "app/dependency_controller.hpp"
#include "platform/explorer.hpp"
#include "platform/local_paths.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <limits>
#include <utility>

namespace zeroday {
namespace {

constexpr quint64 kBytesPerMiB = 1024ULL * 1024ULL;
constexpr qint64 kMsPerSecond = 1000;

QVariant big(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString fromUtf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
QString when(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

} // namespace

// ---- DependencyFolderModel -------------------------------------------------------

int DependencyFolderModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(visible_.size()); }

QHash<int, QByteArray> DependencyFolderModel::roleNames() const {
    return {{PathRole, "path"}, {ProjectRole, "project"}, {KindRole, "kind"}, {ManagerRole, "manager"}, {LockfilesRole, "lockfiles"},
            {ManifestRole, "manifest"}, {FilesRole, "files"}, {BytesRole, "bytes"}, {OnDiskRole, "onDisk"}, {HardLinksRole, "hardLinks"},
            {SharedRole, "shared"}, {LinksRole, "linksSkipped"}, {UnreadableRole, "unreadable"}, {PlaceholdersRole, "placeholders"},
            {LastActivityRole, "lastActivity"}, {AgeDaysRole, "ageDays"}, {WarningsRole, "warnings"}, {SelectableRole, "selectable"},
            {NeedsTickRole, "needsTick"}, {SelectedRole, "selected"}, {RegeneratedByRole, "regeneratedBy"}, {PartialRole, "partial"}};
}

QVariant DependencyFolderModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(visible_.size())) return {};
    const int item = visible_[static_cast<std::size_t>(index.row())];
    const auto& f = folders_[item];
    switch (role) {
    case PathRole: return f.path;
    case ProjectRole: return f.projectPath;
    case KindRole: return fromUtf8(deps::kind_folder(f.kind));
    case ManagerRole: return deps::is_javascript(f.kind) ? fromUtf8(deps::manager_name(f.manager)) : QString();
    case LockfilesRole: return f.lockfiles.join(QStringLiteral(", "));
    case ManifestRole: return f.manifest;
    case FilesRole: return big(f.files);
    case BytesRole: return big(f.bytes);
    case OnDiskRole: return big(f.onDisk);
    case HardLinksRole: return big(f.hardLinkNames);
    case SharedRole: return big(f.sharedFiles);
    case LinksRole: return big(f.linksSkipped);
    case UnreadableRole: return big(f.unreadableFolders);
    case PlaceholdersRole: return big(f.placeholders);
    case LastActivityRole: return when(f.lastActivityMs);
    case AgeDaysRole: return static_cast<qlonglong>(deps::age_days(f.lastActivityMs, now_secs_));
    case WarningsRole: {
        QStringList out;
        for (const auto warning : f.warnings) out << fromUtf8(deps::warning_text(warning));
        return out;
    }
    case SelectableRole: return f.selectable;
    case NeedsTickRole: return f.needsExplicitTick;
    case SelectedRole: return static_cast<bool>(selected_[static_cast<std::size_t>(item)]);
    case RegeneratedByRole:
        return f.kind == deps::Kind::node_modules && f.manager != deps::Manager::unknown
            ? fromUtf8(deps::manager_install_command(f.manager)) : fromUtf8(deps::kind_regenerated_by(f.kind));
    case PartialRole: return f.partial;
    default: return {};
    }
}

void DependencyFolderModel::replace(QList<DependencyFolderInfo> folders, qint64 nowSecs) {
    folders_ = std::move(folders);
    now_secs_ = nowSecs;
    selected_.assign(static_cast<std::size_t>(folders_.size()), false);  // nothing is pre-selected
    rebuild();
}

bool DependencyFolderModel::matches(const DependencyFolderInfo& folder) const {
    if (!drive_.isEmpty() && !folder.path.startsWith(drive_, Qt::CaseInsensitive)) return false;
    if (kind_ == QStringLiteral("node_modules") && folder.kind != deps::Kind::node_modules) return false;
    if (kind_ == QStringLiteral("extras") && folder.kind == deps::Kind::node_modules) return false;
    if (folder.bytes < minimum_bytes_) return false;
    if (older_than_days_ > 0 && deps::age_days(folder.lastActivityMs, now_secs_) < older_than_days_) return false;
    return text_.isEmpty() || folder.path.contains(text_, Qt::CaseInsensitive);
}

void DependencyFolderModel::rebuild() {
    beginResetModel();
    visible_.clear();
    for (int i = 0; i < folders_.size(); ++i) if (matches(folders_[i])) visible_.push_back(i);
    const auto& rows = folders_;
    switch (sort_) {
    case by_size:
        std::stable_sort(visible_.begin(), visible_.end(), [&rows](int a, int b) { return rows[a].bytes > rows[b].bytes; });
        break;
    case by_age:  // least recently changed first; unknown times last
        std::stable_sort(visible_.begin(), visible_.end(), [&rows](int a, int b) {
            const auto ta = rows[a].lastActivityMs > 0 ? rows[a].lastActivityMs : std::numeric_limits<qint64>::max();
            const auto tb = rows[b].lastActivityMs > 0 ? rows[b].lastActivityMs : std::numeric_limits<qint64>::max();
            return ta < tb;
        });
        break;
    case by_path:
        std::stable_sort(visible_.begin(), visible_.end(),
                         [&rows](int a, int b) { return rows[a].path.compare(rows[b].path, Qt::CaseInsensitive) < 0; });
        break;
    }
    endResetModel();
    emit summaryChanged();
}

void DependencyFolderModel::setFilter(const QString& drive, const QString& text, int olderThanDays, int minimumMiB, const QString& kind) {
    drive_ = drive.trimmed();
    text_ = QDir::toNativeSeparators(text.trimmed());
    older_than_days_ = std::max(0, olderThanDays);
    minimum_bytes_ = static_cast<quint64>(std::max(0, minimumMiB)) * kBytesPerMiB;
    kind_ = kind;
    rebuild();
}

void DependencyFolderModel::setSort(int sort) {
    if (sort < by_size || sort > by_path) return;
    sort_ = static_cast<Sort>(sort);
    rebuild();
}

QString DependencyFolderModel::refusal(int item) const {
    const auto& f = folders_[item];
    if (!f.selectable) return tr("This folder belongs to an installed app or tool and can't be selected.");
    if (f.files == 0 && !f.partial) return tr("This folder is empty, so there is nothing to remove.");
    return {};
}

QString DependencyFolderModel::setSelected(int row, bool selected) {
    if (row < 0 || row >= static_cast<int>(visible_.size())) return tr("This folder is no longer listed.");
    const int item = visible_[static_cast<std::size_t>(row)];
    if (selected) {
        if (const auto reason = refusal(item); !reason.isEmpty()) return reason;
    }
    selected_[static_cast<std::size_t>(item)] = selected;
    const auto at = index(row);
    emit dataChanged(at, at, {SelectedRole});
    emit summaryChanged();
    return {};
}

int DependencyFolderModel::selectAllShown() {
    int added = 0;
    for (const int item : visible_) {
        // Folders outside a recognizable project are only ever selected one by one.
        if (selected_[static_cast<std::size_t>(item)] || folders_[item].needsExplicitTick || !refusal(item).isEmpty()) continue;
        selected_[static_cast<std::size_t>(item)] = true;
        ++added;
    }
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
    return added;
}

void DependencyFolderModel::clearSelection() {
    std::fill(selected_.begin(), selected_.end(), false);
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
}

qulonglong DependencyFolderModel::totalBytes() const {
    qulonglong total = 0;
    for (const auto& folder : folders_) total += folder.bytes;
    return total;
}

qulonglong DependencyFolderModel::shownBytes() const {
    qulonglong total = 0;
    for (const int item : visible_) total += folders_[item].bytes;
    return total;
}

qulonglong DependencyFolderModel::selectedCount() const { return static_cast<qulonglong>(std::count(selected_.begin(), selected_.end(), true)); }

qulonglong DependencyFolderModel::selectedBytes() const {
    qulonglong total = 0;
    for (int i = 0; i < folders_.size(); ++i) if (selected_[static_cast<std::size_t>(i)]) total += folders_[i].bytes;
    return total;
}

QStringList DependencyFolderModel::drives() const {
    QStringList out;
    for (const auto& folder : folders_) {
        const auto drive = folder.path.left(2).toUpper();
        if (drive.size() == 2 && drive[1] == u':' && !out.contains(drive)) out.append(drive);
    }
    out.sort();
    return out;
}

// ---- DependencyController ------------------------------------------------------

DependencyController::DependencyController(QObject* parent) : QObject(parent) {
    status_ = tr("Choose where to look, then select Start. Only folder names, sizes and dates are read; nothing is opened or removed.");
}

DependencyController::~DependencyController() {
    cancel_ = true;
    waitForIdle();
}

void DependencyController::waitForIdle() {
    if (thread_) thread_->wait();
}

QString DependencyController::progressText() const {
    if (!busy()) return {};
    return tr("Searching: %1 folders checked, %2 dependency folders found").arg(searched_).arg(found_);
}

QString DependencyController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

void DependencyController::setIncludeExtras(bool value) {
    if (include_extras_ == value) return;
    include_extras_ = value;
    emit optionsChanged();
}

bool DependencyController::start(const QStringList& requested) {
    if (thread_) return false;
    QStringList roots;
    for (const auto& input : requested) {
        auto root = QDir::cleanPath(QDir::fromNativeSeparators(input.trimmed()));
        if (root.size() == 2 && root[1] == u':') root += u'/';
        if (root.isEmpty() || !QFileInfo(root).isAbsolute() || !QFileInfo(root).isDir()) continue;
        if (!localPathProblem(root).isEmpty()) continue;
        if (!roots.contains(root, Qt::CaseInsensitive)) roots.append(root);
    }
    if (roots.isEmpty()) { status_ = tr("Choose an existing local folder or drive."); emit changed(); return false; }
    cancel_ = false;
    searched_ = found_ = 0;
    status_ = tr("Looking for dependency folders…");
    const DependencyScanOptions options{roots, include_extras_};
    auto* worker = QThread::create([this, options] {
        auto result = runDependencyScan(options, cancel_, [this](quint64 searched, quint64 found) {
            QMetaObject::invokeMethod(this, [this, searched, found] {
                searched_ = searched; found_ = found;
                emit progressChanged();
            }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable { adoptResult(std::move(result)); },
                                  Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); emit progressChanged(); });
    emit changed();
    emit progressChanged();
    worker->start(QThread::LowPriority);
    return true;
}

void DependencyController::adoptResult(DependencyScanResult result) {
    quint64 insideUnreadable = 0, insideLinks = 0, placeholders = 0, partial = 0, noLockfile = 0, noManifest = 0, installed = 0;
    quint64 hardLinks = 0, onDisk = 0;
    for (const auto& folder : result.folders) {
        insideUnreadable += folder.unreadableFolders;
        insideLinks += folder.linksSkipped;
        placeholders += folder.placeholders;
        hardLinks += folder.hardLinkNames;
        onDisk += folder.onDisk;
        if (folder.partial) ++partial;
        const auto has = [&](deps::Warning w) { return std::find(folder.warnings.begin(), folder.warnings.end(), w) != folder.warnings.end(); };
        if (has(deps::Warning::no_lockfile)) ++noLockfile;
        if (has(deps::Warning::no_manifest)) ++noManifest;
        if (has(deps::Warning::installed_app)) ++installed;
    }
    coverage_.clear();
    const auto row = [&](const QString& label, quint64 count, const QString& unit, const QString& kind) {
        if (count) coverage_.append(QVariantMap{{"label", label}, {"count", big(count)}, {"unit", unit}, {"kind", kind}});
    };
    row(tr("Folders that could not be searched"), result.unreadableFolders, tr("folders"), QStringLiteral("gap"));
    row(tr("Folders inside dependency folders that could not be measured"), insideUnreadable, tr("folders"), QStringLiteral("gap"));
    row(tr("Dependency folders only partly measured"), partial, tr("folders"), QStringLiteral("gap"));
    row(tr("Dependency folders found but not listed (list limit)"), result.notListed, tr("folders"), QStringLiteral("gap"));
    row(tr("Links and junctions not followed while searching"), result.linksSkipped, tr("items"), QStringLiteral("info"));
    row(tr("Links and junctions inside dependency folders, not followed or counted"), insideLinks, tr("items"), QStringLiteral("info"));
    row(tr("Cloud-only files counted at their on-disk size, not downloaded"), placeholders, tr("files"), QStringLiteral("info"));
    row(tr("Extra hard-linked names counted once"), hardLinks, tr("names"), QStringLiteral("info"));
    row(tr("System and version-control folders not searched (Windows, Recycle Bin, .git…)"), result.excludedFolders, tr("folders"), QStringLiteral("excluded"));
    problems_.clear();
    for (const auto& line : result.problems) problems_.append(line);
    const auto count = result.folders.size();
    summary_ = {{"folders", big(static_cast<quint64>(count))}, {"searched", big(result.foldersSearched)},
                {"uniqueBytes", big(result.uniqueBytes)}, {"uniqueOnDisk", big(result.uniqueOnDisk)}, {"onDisk", big(onDisk)},
                {"noLockfile", big(noLockfile)}, {"noManifest", big(noManifest)}, {"installed", big(installed)},
                {"partial", big(partial)}, {"cancelled", result.cancelled}, {"includeExtras", result.includeExtras},
                {"elapsedMs", result.elapsedMs}};
    model_.replace(std::move(result.folders), result.nowSecs);
    has_result_ = true;
    finished_at_ = QDateTime::currentDateTimeUtc();
    const auto seconds = QString::number(static_cast<double>(result.elapsedMs) / static_cast<double>(kMsPerSecond), 'f', 1);
    const bool complete = !result.cancelled && !result.unreadableFolders && !partial && !result.notListed;
    if (result.cancelled) status_ = tr("Stopped after %1 s. Folders found so far are listed; the rest was not searched.").arg(seconds);
    else status_ = tr("Finished in %1 s: %2 folders checked, %3 dependency folders found.").arg(seconds).arg(result.foldersSearched).arg(count);
    emit resultChanged();
    emit changed();
    // Notification text carries counts only, never paths.
    emit finished(complete, tr("%1 dependency folders found; %2 without a lockfile.").arg(count).arg(noLockfile));
}

bool DependencyController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This folder is no longer available.");
    emit changed();
    return false;
}

QList<DependencyFolderInfo> DependencyFolderModel::selectedFolders() const {
    QList<DependencyFolderInfo> out;
    for (int item = 0; item < folders_.size(); ++item)
        if (selected_[static_cast<std::size_t>(item)] && folders_[item].selectable) out.append(folders_[item]);
    return out;
}
} // namespace zeroday
