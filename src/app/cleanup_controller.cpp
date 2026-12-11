#include "app/cleanup_controller.hpp"
#include "app/elevation.hpp"
#include "platform/explorer.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace zeroday {
namespace {

constexpr int kDefaultLogAgeDays = 30;
constexpr quint64 kBytesPerMiB = 1024ULL * 1024ULL;
constexpr qint64 kMsPerSecond = 1000;

QString fromUtf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
QVariant bytes(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString when(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}
QString joined(const std::vector<std::string>& values) {
    QStringList list;
    for (const auto& value : values) list << fromUtf8(value);
    return list.join(QStringLiteral(", "));
}

} // namespace

// ---- CleanupRuleModel ----------------------------------------------------------

int CleanupRuleModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rules_.size()); }

QHash<int, QByteArray> CleanupRuleModel::roleNames() const {
    return {{IdRole, "ruleId"}, {AppRole, "appName"}, {GroupRole, "group"}, {TierRole, "tier"}, {StateRole, "ruleState"}, {ReasonRole, "reason"},
            {FilesRole, "files"}, {BytesRole, "bytes"}, {OnDiskRole, "onDisk"}, {OldestRole, "oldest"}, {NewestRole, "newest"},
            {RecentFilesRole, "recentFiles"}, {RecentBytesRole, "recentBytes"}, {ProtectedRole, "protectedFiles"}, {PlaceholdersRole, "placeholders"},
            {LinksRole, "linksSkipped"}, {RootsRole, "roots"}, {ProcessesRole, "processes"}, {VerifiedRole, "verified"},
            {ProvenanceRole, "provenance"}, {GuidanceRole, "guidance"}, {SelectedRole, "selected"}, {SelectableRole, "selectable"}};
}

QVariant CleanupRuleModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rules_.size()) return {};
    const auto& r = rules_[index.row()];
    switch (role) {
    case IdRole: return fromUtf8(r.rule.id);
    case AppRole: return fromUtf8(r.rule.app);
    case GroupRole: return fromUtf8(r.rule.group);
    case TierRole: return fromUtf8(cleanup::tier_name(r.rule.tier));
    case StateRole: return cleanupStateName(r.state);
    case ReasonRole: return r.reason;
    case FilesRole: return bytes(r.files);
    case BytesRole: return bytes(r.bytes);
    case OnDiskRole: return bytes(r.onDisk);
    case OldestRole: return when(r.oldestMs);
    case NewestRole: return when(r.newestMs);
    case RecentFilesRole: return bytes(r.recentFiles);
    case RecentBytesRole: return bytes(r.recentBytes);
    case ProtectedRole: return bytes(r.protectedFiles);
    case PlaceholdersRole: return bytes(r.placeholders);
    case LinksRole: return bytes(r.linksSkipped);
    case RootsRole: {
        QStringList roots;
        for (const auto& root : r.roots) roots << QDir::toNativeSeparators(root);
        return roots.join(u'\n');
    }
    case ProcessesRole: return joined(r.rule.processes);
    case VerifiedRole: return r.rule.verified;
    case ProvenanceRole: return fromUtf8(r.rule.provenance);
    case GuidanceRole: return fromUtf8(r.rule.guidance);
    case SelectedRole: return isSelected(index.row());
    case SelectableRole: return selectable(index.row());
    default: return {};
    }
}

bool CleanupRuleModel::selectable(int row) const {
    if (row < 0 || row >= rules_.size()) return false;
    const auto& r = rules_[row];
    const bool counted = r.state == CleanupRuleState::measured || r.state == CleanupRuleState::partial;
    return cleanup::actionable(r.rule.tier) && counted && r.files > 0;
}

void CleanupRuleModel::replace(QList<CleanupRuleResult> rules) {
    beginResetModel();
    rules_ = std::move(rules);
    selected_.assign(static_cast<std::size_t>(rules_.size()), false);
    for (int row = 0; row < rules_.size(); ++row)
        selected_[static_cast<std::size_t>(row)] = selectable(row) && cleanup::default_selected(rules_[row].rule.tier, rules_[row].rule.view);
    endResetModel();
    emit summaryChanged();
}

QString CleanupRuleModel::setSelected(int row, bool selected) {
    if (row < 0 || row >= rules_.size()) return tr("This item is no longer listed.");
    if (selected && !selectable(row)) {
        const auto& r = rules_[row];
        if (!cleanup::actionable(r.rule.tier)) return tr("%1 is shown for guidance only and can't be selected.").arg(fromUtf8(r.rule.app));
        if (r.state == CleanupRuleState::skipped_running) return r.reason;
        return tr("Nothing was measured for %1, so there is nothing to select.").arg(fromUtf8(r.rule.app));
    }
    selected_[static_cast<std::size_t>(row)] = selected;
    const auto at = index(row);
    emit dataChanged(at, at, {SelectedRole});
    emit summaryChanged();
    return {};
}

void CleanupRuleModel::clearSelection() {
    std::fill(selected_.begin(), selected_.end(), false);
    if (!rules_.isEmpty()) emit dataChanged(index(0), index(static_cast<int>(rules_.size()) - 1), {SelectedRole});
    emit summaryChanged();
}

qulonglong CleanupRuleModel::selectedCount() const { return static_cast<qulonglong>(std::count(selected_.begin(), selected_.end(), true)); }

qulonglong CleanupRuleModel::selectedBytes() const {
    qulonglong total = 0;
    for (int row = 0; row < rules_.size(); ++row) if (isSelected(row)) total += rules_[row].bytes;
    return total;
}

qulonglong CleanupRuleModel::measuredBytes() const {
    qulonglong total = 0;
    for (int row = 0; row < rules_.size(); ++row) if (selectable(row)) total += rules_[row].bytes;
    return total;
}

// ---- CleanupItemModel ----------------------------------------------------------

int CleanupItemModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(visible_.size()); }

QHash<int, QByteArray> CleanupItemModel::roleNames() const {
    return {{PathRole, "path"}, {NameRole, "name"}, {AppRole, "appName"}, {GroupRole, "group"}, {FolderRole, "folder"}, {TierRole, "tier"},
            {SizeRole, "size"}, {ModifiedRole, "modified"}, {AgeDaysRole, "ageDays"}, {SelectedRole, "selected"},
            {SelectableRole, "selectable"}, {BlockedRole, "blocked"}, {CurrentLogRole, "currentLog"}, {AppRunningRole, "appRunning"},
            {ReportOnlyRole, "reportOnly"}};
}

QString CleanupItemModel::blockedReason(int item) const {
    const auto& row = items_[item];
    if (row.currentLog) return tr("In use: this app is writing this log");
    if (row.tier == cleanup::Tier::report_only) return tr("Shown for information only");
    if (row.appRunning) return tr("In use: %1 is running").arg(row.app);
    return {};
}

QVariant CleanupItemModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(visible_.size())) return {};
    const int item = visible_[static_cast<std::size_t>(index.row())];
    const auto& row = items_[item];
    switch (role) {
    case PathRole: return row.path;
    case NameRole: return QFileInfo(QDir::fromNativeSeparators(row.path)).fileName();
    case AppRole: return row.app;
    case GroupRole: return row.group;
    case FolderRole: return row.folder;
    case TierRole: return fromUtf8(cleanup::tier_name(row.tier));
    case SizeRole: return bytes(row.size);
    case ModifiedRole: return when(row.modifiedMs);
    case AgeDaysRole: return static_cast<qlonglong>(cleanup::age_days(row.modifiedMs / kMsPerSecond, now_secs_));
    case SelectedRole: return static_cast<bool>(selected_[static_cast<std::size_t>(item)]);
    case SelectableRole: return blockedReason(item).isEmpty();
    case BlockedRole: return blockedReason(item);
    case CurrentLogRole: return row.currentLog;
    case AppRunningRole: return row.appRunning;
    case ReportOnlyRole: return row.tier == cleanup::Tier::report_only;
    default: return {};
    }
}

void CleanupItemModel::replace(QList<CleanupItem> items, qint64 nowSecs) {
    items_ = std::move(items);
    now_secs_ = nowSecs;
    std::stable_sort(items_.begin(), items_.end(), [](const CleanupItem& a, const CleanupItem& b) { return a.size > b.size; });
    selected_.assign(static_cast<std::size_t>(items_.size()), false);  // nothing is pre-selected
    rebuild();
}

bool CleanupItemModel::matches(const CleanupItem& item) const {
    if (!group_.isEmpty() && item.group != group_) return false;
    if (!app_.isEmpty() && item.app != app_) return false;
    if (item.size < minimum_bytes_) return false;
    if (older_than_days_ > 0 && cleanup::age_days(item.modifiedMs / kMsPerSecond, now_secs_) < older_than_days_) return false;
    return text_.isEmpty() || item.path.contains(text_, Qt::CaseInsensitive);
}

void CleanupItemModel::rebuild() {
    beginResetModel();
    visible_.clear();
    for (int i = 0; i < items_.size(); ++i) if (matches(items_[i])) visible_.push_back(i);
    endResetModel();
    emit summaryChanged();
}

void CleanupItemModel::setFilter(const QString& group, const QString& app, int olderThanDays, int minimumMiB, const QString& text) {
    group_ = group;
    app_ = app;
    older_than_days_ = std::max(0, olderThanDays);
    minimum_bytes_ = static_cast<quint64>(std::max(0, minimumMiB)) * kBytesPerMiB;
    text_ = text.trimmed();
    rebuild();
}

QString CleanupItemModel::setSelected(int row, bool selected) {
    if (row < 0 || row >= static_cast<int>(visible_.size())) return tr("This item is no longer listed.");
    const int item = visible_[static_cast<std::size_t>(row)];
    if (selected) {
        if (const auto reason = blockedReason(item); !reason.isEmpty()) return reason;
    }
    selected_[static_cast<std::size_t>(item)] = selected;
    const auto at = index(row);
    emit dataChanged(at, at, {SelectedRole});
    emit summaryChanged();
    return {};
}

int CleanupItemModel::selectAllShown() {
    int added = 0;
    for (const int item : visible_) {
        if (selected_[static_cast<std::size_t>(item)] || !blockedReason(item).isEmpty()) continue;
        selected_[static_cast<std::size_t>(item)] = true;
        ++added;
    }
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
    return added;
}

void CleanupItemModel::clearSelection() {
    std::fill(selected_.begin(), selected_.end(), false);
    if (!visible_.empty()) emit dataChanged(index(0), index(static_cast<int>(visible_.size()) - 1), {SelectedRole});
    emit summaryChanged();
}

qulonglong CleanupItemModel::totalBytes() const {
    qulonglong total = 0;
    for (const auto& item : items_) total += item.size;
    return total;
}

qulonglong CleanupItemModel::shownBytes() const {
    qulonglong total = 0;
    for (const int item : visible_) total += items_[item].size;
    return total;
}

qulonglong CleanupItemModel::selectedCount() const { return static_cast<qulonglong>(std::count(selected_.begin(), selected_.end(), true)); }

qulonglong CleanupItemModel::selectedBytes() const {
    qulonglong total = 0;
    for (int i = 0; i < items_.size(); ++i) if (selected_[static_cast<std::size_t>(i)]) total += items_[i].size;
    return total;
}

QStringList CleanupItemModel::apps() const {
    QStringList list;
    for (const auto& item : items_) if (!list.contains(item.app)) list << item.app;
    list.sort(Qt::CaseInsensitive);
    return list;
}

// ---- CleanupController ---------------------------------------------------------

CleanupController::CleanupController(QString appDataFolder, ElevationState* elevation, QObject* parent)
    : QObject(parent), app_data_(std::move(appDataFolder)), elevation_(elevation), history_(0), logs_(kDefaultLogAgeDays) {
    auto load = loadBuiltInCleanupCatalog();
    catalog_ = std::move(load.catalog);
    catalog_issues_ = load.issues;
    if (!app_data_.isEmpty()) current_log_ = QDir(app_data_).filePath(QStringLiteral("logs/zeroday.log"));
    status_ = catalog_issues_.isEmpty()
        ? tr("Select Scan to measure caches, AI history and logs. Only names, sizes and dates are read; nothing is opened or removed.")
        : tr("The cleanup rule catalog is invalid, so scanning is disabled.");
}

CleanupController::~CleanupController() {
    cancel_ = true;
    waitForIdle();
}

void CleanupController::waitForIdle() {
    if (thread_) thread_->wait();
}

QString CleanupController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

QString CleanupController::currentLog() const { return QDir::toNativeSeparators(current_log_); }

bool CleanupController::start() {
    if (thread_) return false;
    if (!catalog_issues_.isEmpty() || catalog_.rules.empty()) {
        status_ = tr("The cleanup rule catalog is invalid, so scanning is disabled.");
        emit changed();
        return false;
    }
    cancel_ = false;
    status_ = tr("Measuring…");
    const auto catalog = catalog_;
    const auto testEnvironment = test_environment_;
    const auto appData = app_data_;
    const bool elevated = elevation_ && elevation_->elevated();
    auto* worker = QThread::create([this, catalog, testEnvironment, appData, elevated] {
        // Environment, process snapshot and Recycle Bin are read on the worker, not the UI thread.
        const auto env = testEnvironment ? *testEnvironment : systemCleanupEnvironment(appData, elevated);
        auto result = runCleanupScan(catalog, env, cancel_, [this](const QString& app) {
            QMetaObject::invokeMethod(this, [this, app] { status_ = tr("Measuring %1…").arg(app); emit changed(); }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable { adoptResult(std::move(result)); }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); });
    emit changed();
    worker->start(QThread::LowPriority);
    return true;
}

void CleanupController::adoptResult(CleanupScanResult result) {
    QList<CleanupRuleResult> caches;
    QVariantMap counts;
    quint64 measured = 0, running = 0, gaps = 0, runningBytes = 0, reportOnlyBytes = 0;
    QStringList runningApps;
    for (const auto& rule : result.rules) {
        if (rule.rule.view == cleanup::View::caches) caches.append(rule);
        const auto state = cleanupStateName(rule.state);
        counts.insert(state, counts.value(state).toInt() + 1);
        if (rule.state == CleanupRuleState::measured) ++measured;
        if (rule.rule.view == cleanup::View::caches && !rule.runningOwners.isEmpty() && cleanup::actionable(rule.rule.tier)) {
            ++running;
            runningBytes += rule.bytes;
            for (const auto& owner : rule.runningOwners)
                if (!runningApps.contains(owner, Qt::CaseInsensitive)) runningApps << owner;
        }
        if (rule.rule.view == cleanup::View::caches && !cleanup::actionable(rule.rule.tier) &&
            (rule.state == CleanupRuleState::measured || rule.state == CleanupRuleState::partial))
            reportOnlyBytes += rule.bytes;
        if (rule.state == CleanupRuleState::partial || rule.state == CleanupRuleState::unreadable ||
            rule.state == CleanupRuleState::needs_admin || rule.state == CleanupRuleState::cancelled || rule.state == CleanupRuleState::unavailable)
            ++gaps;
    }
    rules_.replace(caches);
    history_.replace(result.history, result.nowSecs);
    logs_.replace(result.logs, result.nowSecs);
    has_result_ = true;
    finished_at_ = QDateTime::currentDateTimeUtc();
    summary_ = {{"states", counts}, {"rules", static_cast<int>(result.rules.size())}, {"measured", bytes(measured)},
                {"skippedRunning", bytes(running)}, {"runningBytes", bytes(runningBytes)}, {"runningApps", runningApps.join(QStringLiteral(", "))},
                {"reportOnlyBytes", bytes(reportOnlyBytes)}, {"gaps", bytes(gaps)}, {"cancelled", result.cancelled},
                {"historyTruncated", bytes(result.historyTruncated)}, {"logsTruncated", bytes(result.logsTruncated)},
                {"elapsedMs", result.elapsedMs}};
    const auto seconds = QString::number(static_cast<double>(result.elapsedMs) / 1000.0, 'f', 1);
    if (result.cancelled) status_ = tr("Stopped after %1 s. Rules not finished are marked as not measured.").arg(seconds);
    else if (gaps) status_ = tr("Finished in %1 s. %2 rules not fully measured.").arg(seconds).arg(gaps);
    else status_ = tr("Finished in %1 s.").arg(seconds);
    emit resultChanged();
    emit changed();
    // Notification text carries counts only, never paths.
    emit finished(!result.cancelled && gaps == 0,
                  tr("%1 rules measured, %2 of them for apps that are open; %3 history files and %4 log files listed.")
                      .arg(measured).arg(running).arg(result.history.size()).arg(result.logs.size()));
}

bool CleanupController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This item is no longer available.");
    emit changed();
    return false;
}

QList<CleanupRuleResult> CleanupRuleModel::selectedRules() const {
    QList<CleanupRuleResult> out;
    for (int row = 0; row < rules_.size(); ++row)
        if (isSelected(row) && selectable(row)) out.append(rules_[row]);
    return out;
}

QList<CleanupItem> CleanupItemModel::selectedItems() const {
    QList<CleanupItem> out;
    for (int item = 0; item < items_.size(); ++item)
        if (selected_[static_cast<std::size_t>(item)] && blockedReason(item).isEmpty()) out.append(items_[item]);
    return out;
}
} // namespace zeroday
