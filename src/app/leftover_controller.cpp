#include "app/leftover_controller.hpp"
#include "platform/explorer.hpp"

#include <QDir>
#include <algorithm>
#include <utility>

namespace zeroday {
namespace {

constexpr qint64 kMsPerSecond = 1000;

QVariant big(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString when(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}
bool isRegistry(const LeftoverItem& item) { return item.kind != leftovers::Kind::folder; }
int rank(leftovers::Confidence c) { return static_cast<int>(c); }

} // namespace

// ---- LeftoverModel ---------------------------------------------------------------

int LeftoverModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(visible_.size()); }

QHash<int, QByteArray> LeftoverModel::roleNames() const {
    return {{KindRole, "kind"}, {LocationRole, "location"}, {NameRole, "itemName"}, {PathRole, "path"}, {ConfidenceRole, "confidence"},
            {ReasonsRole, "reasons"}, {MatchedRole, "matched"}, {FilesRole, "files"}, {BytesRole, "bytes"}, {OnDiskRole, "onDisk"},
            {ModifiedRole, "modified"}, {PartialRole, "partial"}, {SelectableRole, "selectable"}, {SelectedRole, "selected"},
            {ProtectedRole, "isProtected"}, {RegistryRole, "isRegistry"}, {FolderRole, "isFolder"}, {BlockedRole, "blocked"}};
}

QVariant LeftoverModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(visible_.size())) return {};
    const int at = visible_[static_cast<std::size_t>(index.row())];
    const auto& item = items_[at];
    switch (role) {
    case KindRole: return QString::fromUtf8(leftovers::kind_name(item.kind).data());
    case LocationRole: return item.location;
    case NameRole: return item.name;
    case PathRole: return item.path;
    case ConfidenceRole: return QString::fromUtf8(leftovers::confidence_name(item.confidence).data());
    case ReasonsRole: return item.reasons;
    case MatchedRole: return item.matched;
    case FilesRole: return big(item.files);
    case BytesRole: return big(item.bytes);
    case OnDiskRole: return big(item.onDisk);
    case ModifiedRole: return when(item.modifiedMs);
    case PartialRole: return item.partial;
    case SelectableRole: return refusal(at).isEmpty();
    case SelectedRole: return static_cast<bool>(selected_[static_cast<std::size_t>(at)]);
    case ProtectedRole: return item.verdict == leftovers::Verdict::protected_item;
    case RegistryRole: return isRegistry(item);
    case FolderRole: return item.kind == leftovers::Kind::folder;
    case BlockedRole: return refusal(at);
    default: return {};
    }
}

void LeftoverModel::replace(QList<LeftoverItem> items) {
    std::stable_sort(items.begin(), items.end(), [](const LeftoverItem& a, const LeftoverItem& b) {
        if (a.verdict != b.verdict) return a.verdict == leftovers::Verdict::listed;
        if (a.confidence != b.confidence) return rank(a.confidence) < rank(b.confidence);
        return a.bytes > b.bytes;
    });
    items_ = std::move(items);
    selected_.assign(static_cast<std::size_t>(items_.size()), false);  // nothing is pre-selected
    rebuild();
}

bool LeftoverModel::matches(const LeftoverItem& item) const {
    if (kind_ == QStringLiteral("folder") && item.kind != leftovers::Kind::folder) return false;
    if (kind_ == QStringLiteral("registry") && !isRegistry(item)) return false;
    if (!confidence_.isEmpty() &&
        QString::fromUtf8(leftovers::confidence_name(item.confidence).data()) != confidence_) return false;
    return text_.isEmpty() || item.path.contains(text_, Qt::CaseInsensitive) || item.name.contains(text_, Qt::CaseInsensitive);
}

void LeftoverModel::rebuild() {
    beginResetModel();
    visible_.clear();
    for (int i = 0; i < items_.size(); ++i) if (matches(items_[i])) visible_.push_back(i);
    endResetModel();
    emit summaryChanged();
}

void LeftoverModel::setFilter(const QString& kind, const QString& confidence, const QString& text) {
    kind_ = kind;
    confidence_ = confidence;
    text_ = text.trimmed();
    rebuild();
}

QString LeftoverModel::refusal(int item) const {
    const auto& it = items_[item];
    if (it.verdict == leftovers::Verdict::protected_item) return tr("A program started from this folder is running, so it can't be selected.");
    return {};
}

QString LeftoverModel::setSelected(int row, bool selected) {
    if (row < 0 || row >= static_cast<int>(visible_.size())) return tr("This item is no longer listed.");
    const int at = visible_[static_cast<std::size_t>(row)];
    if (selected) {
        if (const auto reason = refusal(at); !reason.isEmpty()) return reason;
    }
    selected_[static_cast<std::size_t>(at)] = selected;
    const auto idx = index(row);
    emit dataChanged(idx, idx, {SelectedRole});
    emit summaryChanged();
    return {};
}

int LeftoverModel::selectHighShown() {
    int added = 0;
    for (const int at : visible_) {
        if (selected_[static_cast<std::size_t>(at)] || items_[at].confidence != leftovers::Confidence::high || !refusal(at).isEmpty()) continue;
        selected_[static_cast<std::size_t>(at)] = true;
        ++added;
    }
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
    return added;
}

void LeftoverModel::clearSelection() {
    std::fill(selected_.begin(), selected_.end(), false);
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
}

qulonglong LeftoverModel::shownBytes() const {
    qulonglong total = 0;
    for (const int at : visible_) total += items_[at].bytes;
    return total;
}

qulonglong LeftoverModel::selectedCount() const { return static_cast<qulonglong>(std::count(selected_.begin(), selected_.end(), true)); }

qulonglong LeftoverModel::selectedBytes() const {
    qulonglong total = 0;
    for (int i = 0; i < items_.size(); ++i) if (selected_[static_cast<std::size_t>(i)]) total += items_[i].bytes;
    return total;
}

qulonglong LeftoverModel::selectedRegistry() const {
    qulonglong total = 0;
    for (int i = 0; i < items_.size(); ++i) if (selected_[static_cast<std::size_t>(i)] && isRegistry(items_[i])) ++total;
    return total;
}

qulonglong LeftoverModel::selectedLow() const {
    qulonglong total = 0;
    for (int i = 0; i < items_.size(); ++i)
        if (selected_[static_cast<std::size_t>(i)] && items_[i].confidence == leftovers::Confidence::low) ++total;
    return total;
}

qulonglong LeftoverModel::countOf() const {
    return static_cast<qulonglong>(std::count_if(items_.begin(), items_.end(), [](const LeftoverItem& i) {
        return i.confidence == leftovers::Confidence::high && i.verdict == leftovers::Verdict::listed;
    }));
}

// ---- LeftoverController ----------------------------------------------------------

LeftoverController::LeftoverController(QObject* parent) : QObject(parent) {
    status_ = tr("Select Scan to look for leftovers. Registry keys are only read and folders are only listed; nothing is opened, changed or removed.");
}

LeftoverController::~LeftoverController() {
    cancel_ = true;
    waitForIdle();
}

void LeftoverController::waitForIdle() {
    if (thread_) thread_->wait();
}

QString LeftoverController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QString LeftoverController::clearHistory() {
    if (thread_) return tr("Wait for the search to finish.");
    const auto error = clearInstalledAppHistory(database_);
    if (error.isEmpty()) { history_.insert(QStringLiteral("recorded"), 0); history_.insert(QStringLiteral("gone"), 0); emit resultChanged(); }
    return error;
}

bool LeftoverController::start() {
    if (thread_) return false;
    cancel_ = false;
    progress_.clear();
    status_ = tr("Looking for leftovers…");
    const auto injected = test_environment_;
    const auto database = database_;
    auto* worker = QThread::create([this, injected, database] {
        // The registry, service and process reads happen on the worker, not the UI thread.
        auto env = injected ? *injected : systemLeftoverEnvironment();
        AppHistory history;
        if (!database.isEmpty() && env.installedApps) {
            auto apps = env.installedApps();
            history = updateInstalledAppHistory(database, apps, QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
            for (const auto& name : history.gone)
                if (!env.knownUninstalled.contains(name, Qt::CaseInsensitive)) env.knownUninstalled << name;
            env.installedApps = [apps = std::move(apps)] { return apps; };
        }
        const QVariantMap historyMap{{"available", !database.isEmpty() && history.error.isEmpty()}, {"recorded", history.recorded},
                                     {"gone", static_cast<int>(history.gone.size())}, {"since", history.firstSeen.left(10)},
                                     {"error", history.error}};
        QMetaObject::invokeMethod(this, [this, historyMap] { history_ = historyMap; }, Qt::QueuedConnection);
        auto result = runLeftoverScan(env, cancel_, [this](const QString& step) {
            QMetaObject::invokeMethod(this, [this, step] { progress_ = step; emit changed(); }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable { adoptResult(std::move(result)); }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); });
    emit changed();
    worker->start(QThread::LowPriority);
    return true;
}

void LeftoverController::adoptResult(LeftoverScanResult result) {
    quint64 high = 0, medium = 0, low = 0, folders = 0, registry = 0, inUse = 0, partial = 0, bytes = 0;
    for (const auto& item : result.items) {
        if (item.verdict == leftovers::Verdict::protected_item) { ++inUse; continue; }
        switch (item.confidence) {
        case leftovers::Confidence::high: ++high; break;
        case leftovers::Confidence::medium: ++medium; break;
        case leftovers::Confidence::low: ++low; break;
        }
        if (isRegistry(item)) ++registry; else { ++folders; bytes += item.bytes; }
        if (item.partial) ++partial;
    }
    coverage_.clear();
    const auto row = [&](const QString& label, quint64 count, const QString& unit, const QString& kind) {
        if (count) coverage_.append(QVariantMap{{"label", label}, {"count", big(count)}, {"unit", unit}, {"kind", kind}});
    };
    row(tr("Folders that could not be listed or measured fully"), result.unreadableFolders, tr("folders"), QStringLiteral("gap"));
    row(tr("Folders only partly measured (sizes are lower bounds)"), partial, tr("items"), QStringLiteral("gap"));
    row(tr("Found but not listed (list limit)"), result.notListed, tr("items"), QStringLiteral("gap"));
    row(tr("Links and junctions not followed"), result.linksSkipped, tr("items"), QStringLiteral("info"));
    row(tr("Not offered: Windows, Microsoft, driver and shared-runtime names"), result.excludedSystem, tr("items"), QStringLiteral("excluded"));
    row(tr("Not offered: belongs to an installed app"), result.excludedInstalled, tr("items"), QStringLiteral("excluded"));
    row(tr("Not offered: used by a service, startup entry, running program or the PATH"), result.excludedReferenced, tr("items"), QStringLiteral("excluded"));
    summary_ = {{"installedApps", big(result.installedApps)}, {"orphanEntries", big(result.orphanEntries)}, {"high", big(high)},
                {"medium", big(medium)}, {"low", big(low)}, {"folders", big(folders)}, {"registry", big(registry)},
                {"inUse", big(inUse)}, {"folderBytes", big(bytes)}, {"foldersExamined", big(result.foldersExamined)},
                {"keysExamined", big(result.keysExamined)}, {"cancelled", result.cancelled}, {"gaps", result.gaps},
                {"elapsedMs", result.elapsedMs}};
    const auto listed = high + medium + low;
    const bool complete = !result.cancelled && !result.unreadableFolders && !partial && !result.notListed;
    model_.replace(std::move(result.items));
    has_result_ = true;
    finished_at_ = QDateTime::currentDateTimeUtc();
    const auto seconds = QString::number(static_cast<double>(result.elapsedMs) / static_cast<double>(kMsPerSecond), 'f', 1);
    if (result.cancelled) status_ = tr("Stopped after %1 s. Items found so far are listed; the rest was not checked.").arg(seconds);
    else status_ = tr("Finished in %1 s: %2 installed apps read, %3 possible leftovers listed.").arg(seconds).arg(result.installedApps).arg(listed);
    progress_.clear();
    emit resultChanged();
    emit changed();
    // Notification text carries counts only, never paths or names.
    emit finished(complete, tr("%1 possible leftovers listed (%2 high, %3 medium, %4 low confidence).").arg(listed).arg(high).arg(medium).arg(low));
}

bool LeftoverController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This folder is no longer available.");
    emit changed();
    return false;
}

QList<LeftoverItem> LeftoverModel::selectedItems() const {
    QList<LeftoverItem> out;
    for (int item = 0; item < items_.size(); ++item)
        if (selected_[static_cast<std::size_t>(item)] && refusal(item).isEmpty()) out.append(items_[item]);
    return out;
}
} // namespace zeroday
