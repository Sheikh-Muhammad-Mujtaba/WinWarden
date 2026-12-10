#include "app/duplicate_controller.hpp"
#include "platform/scan_exclusions.hpp"
#include "app/ui_state.hpp"
#include "platform/explorer.hpp"
#include "platform/local_paths.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace zeroday {
namespace {

constexpr quint64 kBytesPerKiB = 1024;
constexpr quint64 kBytesPerMiB = 1024 * 1024;
constexpr int kMaxMinimumKiB = 1024 * 1024;  // 1 GiB
constexpr int kMaxPreferredFolders = 10;

QVariant big(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString fromUtf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
QString localTime(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

} // namespace

// ---- DuplicateGroupModel -------------------------------------------------------

int DuplicateGroupModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}

QVariant DuplicateGroupModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(visible_.size())) return {};
    const auto& group = groups_[static_cast<std::size_t>(visible_[static_cast<std::size_t>(index.row())])];
    const auto copies = static_cast<std::size_t>(group.info.copies.size());
    switch (role) {
    case Sha256Role: return group.info.sha256;
    case SizeRole: return big(group.info.size);
    case WastedRole: return big(dupes::wasted_bytes(group.info.size, copies));
    case CopyCountRole: return static_cast<int>(copies);
    case SelectedRole: return static_cast<int>(std::count(group.remove.begin(), group.remove.end(), true));
    case ReasonRole: return group.reason;
    case OpenFindingRole: return group.info.openFinding;
    case CopiesRole: {
        QVariantList rows;
        for (std::size_t i = 0; i < copies; ++i) {
            const auto& copy = group.info.copies[static_cast<qsizetype>(i)];
            rows.append(QVariantMap{{"path", copy.path}, {"drive", copy.path.left(2)},
                                    {"modified", localTime(copy.modifiedMs)}, {"created", localTime(copy.createdMs)},
                                    {"remove", group.remove[i]}, {"protected", copy.protectedLocation},
                                    {"disposable", copy.disposable}, {"links", copy.hardLinkNames}});
        }
        return rows;
    }
    default: return {};
    }
}

QHash<int, QByteArray> DuplicateGroupModel::roleNames() const {
    return {{Sha256Role, "sha256"}, {SizeRole, "size"}, {WastedRole, "wasted"}, {CopyCountRole, "copyCount"},
            {CopiesRole, "copies"}, {SelectedRole, "selected"}, {ReasonRole, "reason"}, {OpenFindingRole, "openFinding"}};
}

void DuplicateGroupModel::replace(QList<DuplicateGroupInfo> groups) {
    beginResetModel();
    groups_.clear();
    groups_.reserve(static_cast<std::size_t>(groups.size()));
    for (auto& info : groups) {
        const auto count = static_cast<std::size_t>(info.copies.size());
        groups_.push_back({std::move(info), std::vector<bool>(count, false), {}});
    }
    visible_.clear();
    for (std::size_t i = 0; i < groups_.size(); ++i)
        if (matches(groups_[i])) visible_.push_back(static_cast<int>(i));
    endResetModel();
}

bool DuplicateGroupModel::matches(const Group& group) const {
    if (group.info.size < minimum_) return false;
    const bool needCopy = !drive_.isEmpty() || !folder_.isEmpty() || !extension_.isEmpty();
    if (!needCopy) return true;
    return std::any_of(group.info.copies.begin(), group.info.copies.end(), [&](const DuplicateCopyInfo& copy) {
        if (!drive_.isEmpty() && !copy.path.startsWith(drive_, Qt::CaseInsensitive)) return false;
        if (!folder_.isEmpty() && !copy.path.contains(folder_, Qt::CaseInsensitive)) return false;
        if (!extension_.isEmpty() && !copy.path.endsWith(extension_, Qt::CaseInsensitive)) return false;
        return true;
    });
}

void DuplicateGroupModel::rebuild() {
    beginResetModel();
    visible_.clear();
    for (std::size_t i = 0; i < groups_.size(); ++i)
        if (matches(groups_[i])) visible_.push_back(static_cast<int>(i));
    endResetModel();
}

void DuplicateGroupModel::setFilter(const QString& drive, const QString& folder, const QString& extension, quint64 minimumBytes) {
    drive_ = drive.trimmed();
    folder_ = QDir::toNativeSeparators(folder.trimmed());
    extension_ = extension.trimmed();
    if (!extension_.isEmpty() && !extension_.startsWith(u'.')) extension_.prepend(u'.');
    minimum_ = minimumBytes;
    rebuild();
}

QString DuplicateGroupModel::setRemove(int row, int copy, bool remove) {
    if (row < 0 || row >= static_cast<int>(visible_.size())) return tr("That group is no longer listed.");
    auto& group = groups_[static_cast<std::size_t>(visible_[static_cast<std::size_t>(row)])];
    if (copy < 0 || static_cast<std::size_t>(copy) >= group.remove.size()) return tr("That copy is no longer listed.");
    auto proposed = group.remove;
    proposed[static_cast<std::size_t>(copy)] = remove;
    if (!dupes::keeps_one(proposed)) return tr("Every group keeps at least one copy. Keep another copy first.");
    group.remove = std::move(proposed);
    group.reason = tr("Chosen by you");
    const auto at = index(row);
    emit dataChanged(at, at, {CopiesRole, SelectedRole, ReasonRole});
    return {};
}

int DuplicateGroupModel::smartSelect(dupes::Strategy strategy, const std::vector<std::string>& preferred) {
    int marked = 0;
    for (const auto row : visible_) {
        auto& group = groups_[static_cast<std::size_t>(row)];
        std::vector<dupes::Copy> copies;
        for (const auto& copy : group.info.copies)
            copies.push_back({copy.path.toStdString(), copy.modifiedMs, copy.createdMs, copy.protectedLocation, group.info.openFinding});
        auto selection = dupes::smart_select(copies, strategy, preferred);
        if (!dupes::keeps_one(selection.remove)) continue;  // the core never proposes this; refuse anyway
        marked += static_cast<int>(std::count(selection.remove.begin(), selection.remove.end(), true));
        group.remove = std::move(selection.remove);
        group.reason = fromUtf8(selection.reason);
        if (group.info.openFinding) group.reason += tr("; a finding for this content still needs review, so nothing was selected");
    }
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {CopiesRole, SelectedRole, ReasonRole});
    return marked;
}

void DuplicateGroupModel::clearSelection() {
    for (auto& group : groups_) {
        std::fill(group.remove.begin(), group.remove.end(), false);
        group.reason.clear();
    }
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {CopiesRole, SelectedRole, ReasonRole});
}

quint64 DuplicateGroupModel::fileCount() const {
    quint64 total = 0;
    for (const auto& group : groups_) total += static_cast<quint64>(group.info.copies.size());
    return total;
}

quint64 DuplicateGroupModel::wastedBytes() const {
    quint64 total = 0;
    for (const auto& group : groups_) total += dupes::wasted_bytes(group.info.size, static_cast<std::size_t>(group.info.copies.size()));
    return total;
}

quint64 DuplicateGroupModel::selectedFiles() const {
    quint64 total = 0;
    for (const auto& group : groups_) total += static_cast<quint64>(std::count(group.remove.begin(), group.remove.end(), true));
    return total;
}

quint64 DuplicateGroupModel::selectedBytes() const {
    quint64 total = 0;
    for (const auto& group : groups_)
        total += group.info.size * static_cast<quint64>(std::count(group.remove.begin(), group.remove.end(), true));
    return total;
}

QStringList DuplicateGroupModel::drives() const {
    QStringList out;
    for (const auto& group : groups_)
        for (const auto& copy : group.info.copies) {
            const auto drive = copy.path.left(2).toUpper();
            if (!out.contains(drive)) out.append(drive);
        }
    out.sort();
    return out;
}

// ---- DuplicateController -------------------------------------------------------

DuplicateController::DuplicateController(QString database, UiState* ui, QObject* parent)
    : QObject(parent), database_(std::move(database)), ui_(ui) {
    status_ = tr("Choose where to look, then select Start. Files are only read; nothing is changed or removed.");
    connect(&model_, &QAbstractItemModel::dataChanged, this, &DuplicateController::selectionChanged);
    connect(&model_, &QAbstractItemModel::modelReset, this, &DuplicateController::selectionChanged);
}

DuplicateController::~DuplicateController() {
    cancel_ = true;
    waitForIdle();
}

void DuplicateController::waitForIdle() {
    if (thread_) thread_->wait();
}

double DuplicateController::progress() const {
    return total_ ? static_cast<double>(done_) / static_cast<double>(total_) : -1.0;
}

QString DuplicateController::progressText() const {
    if (!busy()) return {};
    if (!total_) return tr("%1: %2 files").arg(phase_).arg(done_);
    return tr("%1: %2 of %3 files").arg(phase_).arg(done_).arg(total_);
}

QString DuplicateController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QVariantMap DuplicateController::summary() const {
    return {{"groups", big(model_.groupCount())}, {"shown", big(model_.shownCount())}, {"files", big(model_.fileCount())},
            {"wasted", big(model_.wastedBytes())}, {"selectedFiles", big(model_.selectedFiles())},
            {"selectedBytes", big(model_.selectedBytes())}};
}

QStringList DuplicateController::strategies() const {
    QStringList out;
    for (std::size_t i = 0; i < dupes::kStrategyCount; ++i) out.append(fromUtf8(dupes::strategy_name(static_cast<dupes::Strategy>(i))));
    return out;
}

void DuplicateController::setExcludeSecrets(bool value) { if (rules_.secrets != value) { rules_.secrets = value; emit rulesChanged(); } }
void DuplicateController::setExcludeDependencies(bool value) { if (rules_.dependency_trees != value) { rules_.dependency_trees = value; emit rulesChanged(); } }
void DuplicateController::setExcludeProjects(bool value) { if (rules_.code_projects != value) { rules_.code_projects = value; emit rulesChanged(); } }
void DuplicateController::setExcludeToolData(bool value) { if (rules_.tool_data != value) { rules_.tool_data = value; emit rulesChanged(); } }
void DuplicateController::setMinimumKiB(int value) {
    const auto bytes = static_cast<quint64>(std::clamp(value, 1, kMaxMinimumKiB)) * kBytesPerKiB;
    if (rules_.minimum_bytes == bytes) return;
    rules_.minimum_bytes = bytes;
    emit rulesChanged();
}

bool DuplicateController::start(const QStringList& requested) {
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
    done_ = total_ = 0;
    phase_ = tr("Listing");
    status_ = tr("Looking for duplicates…");
    DuplicateScanOptions options{roots, rules_, {}, {}, database_, ui_ ? ui_->reuseHashes() : true,
                                 ui_ ? static_cast<unsigned>(ui_->maxHashWorkers()) : 0u};
    auto* worker = QThread::create([this, options]() mutable {
        options.protectedLocations = systemScanExclusions();
        options.neverProjectFolders = {QDir::homePath(), QDir::cleanPath(QDir::homePath() + QStringLiteral("/.."))};
        auto result = runDuplicateScan(options, cancel_, [this](const QString& phase, quint64 done, quint64 total) {
            QMetaObject::invokeMethod(this, [this, phase, done, total] {
                phase_ = phase; done_ = done; total_ = total;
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

void DuplicateController::adoptResult(DuplicateScanResult result) {
    coverage_.clear();
    for (std::size_t i = 1; i < dupes::kReasonCount; ++i) {
        if (!result.excluded[i]) continue;
        const auto reason = static_cast<dupes::Reason>(i);
        const bool folders = reason == dupes::Reason::code_project || reason == dupes::Reason::dependency_tree || reason == dupes::Reason::tool_data ||
                             reason == dupes::Reason::installed_program;
        coverage_.append(QVariantMap{{"label", fromUtf8(dupes::reason_label(reason))}, {"count", big(result.excluded[i])},
                                     {"unit", folders ? tr("folders") : tr("files")}, {"kind", "excluded"}});
    }
    const auto gap = [&](const QString& label, quint64 count, const QString& unit) {
        if (count) coverage_.append(QVariantMap{{"label", label}, {"count", big(count)}, {"unit", unit}, {"kind", "gap"}});
    };
    gap(tr("Folders that could not be read"), result.unreadableFolders, tr("folders"));
    gap(tr("Files that could not be read"), result.hashFailed, tr("files"));
    gap(tr("Files that changed while being checked"), result.changed, tr("files"));
    gap(tr("Cloud-only files, not downloaded"), result.placeholders, tr("files"));
    gap(tr("Links and junctions not followed"), result.linksSkipped, tr("items"));
    if (result.hardLinkNames)
        coverage_.append(QVariantMap{{"label", tr("Hard-linked names of one file (not duplicates; removing one frees nothing)")},
                                     {"count", big(result.hardLinkNames)}, {"unit", tr("names")}, {"kind", "info"}});
    problems_.clear();
    for (const auto& line : result.problems) problems_.append(line);
    finished_at_ = QDateTime::currentDateTimeUtc();
    const auto groups = result.groups.size();
    model_.replace(std::move(result.groups));
    has_result_ = true;
    const auto seconds = QString::number(static_cast<double>(result.elapsedMs) / 1000.0, 'f', 1);
    const bool complete = !result.cancelled && !result.unreadableFolders && !result.hashFailed && !result.changed;
    if (result.cancelled) status_ = tr("Stopped after %1 s. Groups found so far are listed; the rest was not checked.").arg(seconds);
    else status_ = tr("Finished in %1 s: %2 files listed, %3 compared, %4 hashed (%5 reused).")
        .arg(seconds).arg(result.filesListed).arg(result.candidates).arg(result.hashed).arg(result.reused);
    emit resultChanged();
    emit changed();
    emit selectionChanged();
    // Counts only, never paths.
    emit finished(complete, tr("%1 duplicate groups found.").arg(groups));
}

void DuplicateController::setFilter(const QString& drive, const QString& folder, const QString& extension, int minimumMiB) {
    model_.setFilter(drive, folder, extension, static_cast<quint64>(std::max(0, minimumMiB)) * kBytesPerMiB);
}

bool DuplicateController::setRemove(int row, int copy, bool remove) {
    const auto error = model_.setRemove(row, copy, remove);
    if (error.isEmpty()) return true;
    status_ = error;
    emit changed();
    return false;
}

void DuplicateController::smartSelect(int strategy) {
    if (strategy < 0 || strategy >= static_cast<int>(dupes::kStrategyCount)) return;
    std::vector<std::string> preferred;
    for (const auto& folder : preferred_) preferred.push_back(folder.toStdString());
    const auto marked = model_.smartSelect(static_cast<dupes::Strategy>(strategy), preferred);
    status_ = tr("Smart select marked %1 copies to remove in the groups shown. Nothing has been removed; review each group.").arg(marked);
    emit changed();
}

void DuplicateController::clearSelection() {
    model_.clearSelection();
    status_ = tr("Selection cleared.");
    emit changed();
}

void DuplicateController::addPreferredFolder(const QString& path) {
    const auto folder = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (folder.isEmpty() || preferred_.contains(folder, Qt::CaseInsensitive) || preferred_.size() >= kMaxPreferredFolders) return;
    preferred_.append(folder);
    emit rulesChanged();
}

void DuplicateController::removePreferredFolder(int index) {
    if (index < 0 || index >= preferred_.size()) return;
    preferred_.removeAt(index);
    emit rulesChanged();
}

bool DuplicateController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This file is no longer available.");
    emit changed();
    return false;
}

QList<DuplicateGroupModel::MarkedCopy> DuplicateGroupModel::markedCopies() const {
    QList<MarkedCopy> out;
    for (const auto& group : groups_) {
        if (!dupes::keeps_one(group.remove)) continue;  // never: the model refuses it; checked again here
        QString kept;
        for (std::size_t i = 0; i < group.remove.size() && kept.isEmpty(); ++i)
            if (!group.remove[i]) kept = group.info.copies[static_cast<qsizetype>(i)].path;
        for (std::size_t i = 0; i < group.remove.size(); ++i) {
            if (!group.remove[i]) continue;
            const auto& copy = group.info.copies[static_cast<qsizetype>(i)];
            out.append({copy.path, kept, group.info.sha256, group.info.size, copy.modifiedMs});
        }
    }
    return out;
}
} // namespace zeroday
