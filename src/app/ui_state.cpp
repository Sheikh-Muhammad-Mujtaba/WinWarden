#include "app/ui_state.hpp"
#include "app/investigation_controller.hpp"
#include <QClipboard>
#include <QGuiApplication>
#include <QDebug>
#include <QDir>
#include <QSettings>
#include <QSet>
#include <QThread>
#include <algorithm>
#include "core/html_report.hpp"
#include "core/resource_policy.hpp"
#include "platform/system_profile.hpp"
namespace zeroday {
namespace {
constexpr int kHeartbeatMs = 250;
// A delay this long is noticeable to a person using the app.
constexpr int kStallMs = 500;
constexpr int kMaxWorkerSetting = 64;
}
DirectoryTreeModel::DirectoryTreeModel(QAbstractItemModel* files, QObject* parent)
    : QAbstractItemModel(parent), files_(files) {
    rebuild_timer_.setSingleShot(true); rebuild_timer_.setInterval(100);
    connect(&rebuild_timer_, &QTimer::timeout, this, &DirectoryTreeModel::rebuild);
    const auto schedule = [this] { if (!rebuild_timer_.isActive()) rebuild_timer_.start(); };
    connect(files_, &QAbstractItemModel::rowsInserted, this, schedule);
    connect(files_, &QAbstractItemModel::rowsRemoved, this, schedule);
    connect(files_, &QAbstractItemModel::modelReset, this, schedule);
    rebuild();
}
int DirectoryTreeModel::nodeFor(const QModelIndex& index) const { return index.isValid() ? int(index.internalId()) - 1 : -1; }
QModelIndex DirectoryTreeModel::index(int row, int column, const QModelIndex& parentIndex) const {
    if (column != 0 || nodes_.isEmpty()) return {};
    const int parentNode = nodeFor(parentIndex);
    const auto& children = parentNode < 0 ? nodes_[0].children : nodes_[parentNode].children;
    if (row < 0 || row >= children.size()) return {};
    const int node = children[row];
    return createIndex(row, column, quintptr(node + 1));
}
QModelIndex DirectoryTreeModel::parent(const QModelIndex& child) const {
    const int node = nodeFor(child);
    if (node <= 0 || node >= nodes_.size()) return {};
    const int parentNode = nodes_[node].parent;
    if (parentNode <= 0) return {};
    const int grand = nodes_[parentNode].parent;
    const auto& siblings = grand < 0 ? nodes_[0].children : nodes_[grand].children;
    return createIndex(siblings.indexOf(parentNode), 0, quintptr(parentNode + 1));
}
int DirectoryTreeModel::rowCount(const QModelIndex& parentIndex) const {
    if (parentIndex.column() > 0 || nodes_.isEmpty()) return 0;
    const int node = nodeFor(parentIndex);
    return node < 0 ? nodes_[0].children.size() : nodes_[node].children.size();
}
QVariant DirectoryTreeModel::data(const QModelIndex& index, int role) const {
    const int node = nodeFor(index);
    if (node < 0 || node >= nodes_.size()) return {};
    if (role == NameRole) return nodes_[node].name;
    if (role == PathRole) return QDir::toNativeSeparators(nodes_[node].path);
    if (role == FileCountRole) return nodes_[node].files;
    return {};
}
QHash<int, QByteArray> DirectoryTreeModel::roleNames() const { return {{NameRole, "name"}, {PathRole, "path"}, {FileCountRole, "fileCount"}}; }
void DirectoryTreeModel::rebuild() {
    QVector<Node> next{{QStringLiteral("Files"), {}, -1, 0, {}}};
    QHash<QString, int> byKey;
    int pathRole = -1;
    const auto roles = files_->roleNames();
    for (auto it = roles.begin(); it != roles.end(); ++it) if (it.value() == "path") pathRole = it.key();
    if (pathRole >= 0) for (int row = 0; row < files_->rowCount(); ++row) {
        const QString full = QDir::fromNativeSeparators(files_->data(files_->index(row, 0), pathRole).toString());
        const int slash = full.lastIndexOf('/');
        if (slash < 0) continue;
        const auto parts = full.left(slash).split('/', Qt::SkipEmptyParts);
        int parentNode = 0; QString accumulated;
        for (const auto& part : parts) {
            accumulated += (accumulated.isEmpty() ? QString{} : QStringLiteral("/")) + part;
            const QString key = QString::number(parentNode) + QLatin1Char('|') + part.toCaseFolded();
            int node = byKey.value(key, -1);
            if (node < 0) {
                node = next.size(); byKey.insert(key, node);
                next.append(Node{part, accumulated, parentNode, 0, {}});
                next[parentNode].children.append(node);
            }
            ++next[node].files; parentNode = node;
        }
    }
    beginResetModel(); nodes_ = std::move(next); endResetModel();
}
QVariantMap ReviewRows::normalize(QVariantMap row) {
    if (row.value("path").toString().isEmpty()) row["path"] = row.value("filePath", row.value("location"));
    if (row.value("sha256").toString().isEmpty()) row["sha256"] = row.value("fileSha256");
    if (row.value("rule").toString().isEmpty()) row["rule"] = row.value("ruleId", row.value("indicator"));
    // Review priorities, not CVSS scores or claims that the artifact executed.
    const auto verdict = row.value("verdict").toString();
    const auto evidence = row.value("evidence").toString();
    // "Trusted" is the user's disposition; it never outranks a published indicator match.
    const auto level = report::classify_severity(verdict.toStdString(), evidence.toStdString(),
        row.value("tier").toString().toStdString(), row.value("trusted").toBool(), row.value("trustConflict").toBool());
    const auto label = report::severity_label(level);
    const QString severity = QString::fromLatin1(label.data(), static_cast<qsizetype>(label.size()));
    row["severity"] = severity;
    row["priority"] = severity == "High" ? 1 : severity == "Medium" ? 2 : severity == "Info" ? 4 : 5;
    row["localFile"] = row.value("artifactKind") == "local_file" ||
        (!row.value("sha256").toString().isEmpty() && row.contains("path") && !row.contains("location"));
    return row;
}
namespace {
// New findings are shown in batches at most this often (milliseconds).
constexpr int kFlushIntervalMs = 150;
// Live rows kept for review; older live rows stay in the database and saved reports.
constexpr int kMaxLiveRows = 5000;
}
ReviewRows::ReviewRows(QAbstractListModel* live, InvestigationController* reports, QObject* parent)
    : QAbstractListModel(parent), live_(live), reports_(reports) {
    rebuild_.setSingleShot(true); rebuild_.setInterval(50);
    flush_.setSingleShot(true); flush_.setInterval(kFlushIntervalMs);
    auto scheduleRebuild = [this] { if (!rebuild_.isActive()) rebuild_.start(); };
    connect(live_, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; ++row) pending_.append(liveRow(row));
        if (!flush_.isActive()) flush_.start();
    });
    connect(live_, &QAbstractItemModel::modelReset, this, scheduleRebuild);
    connect(live_, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex& top, const QModelIndex& bottom) {
        updateLiveRows(top.row(), bottom.row());
    });
    connect(reports_, &InvestigationController::reportChanged, this, scheduleRebuild);
    connect(&rebuild_, &QTimer::timeout, this, &ReviewRows::rebuild);
    connect(&flush_, &QTimer::timeout, this, &ReviewRows::flushPending);
}
QVariantMap ReviewRows::liveRow(int row) const {
    QVariantMap map;
    const auto roles = live_->roleNames();
    const auto index = live_->index(row);
    for (auto it = roles.begin(); it != roles.end(); ++it) map[QString::fromUtf8(it.value())] = live_->data(index, it.key());
    return normalize(map);
}
void ReviewRows::flushPending() {
    QVariantList fresh;
    for (const auto& row : std::as_const(pending_)) {
        const auto id = row.value("id").toString();
        if (index_by_id_.contains(id)) continue;
        index_by_id_.insert(id, int(rows_.size() + fresh.size()));
        fresh.append(row);
    }
    pending_.clear();
    if (fresh.isEmpty()) return;
    beginInsertRows({}, int(rows_.size()), int(rows_.size() + fresh.size() - 1));
    rows_.append(fresh);
    endInsertRows();
    if (rows_.size() > kMaxLiveRows) rebuild();  // rare: trim to the newest rows in one reset
}
void ReviewRows::updateLiveRows(int first, int last) {
    for (int row = first; row <= last && row < live_->rowCount(); ++row) {
        const auto map = liveRow(row);
        const auto at = index_by_id_.value(map.value("id").toString(), -1);
        if (at < 0 || at >= rows_.size()) continue;
        auto merged = rows_[at].toMap();
        // Keep report-only fields; take the live disposition and trust state.
        for (const auto* key : {"ignored", "trusted", "trustedUtc", "trustNote", "trustConflict", "severity", "priority"})
            merged[QString::fromLatin1(key)] = map.value(QString::fromLatin1(key));
        rows_[at] = merged;
        const auto changed = index(at);
        emit dataChanged(changed, changed, {EntryRole});
    }
}
QVariant ReviewRows::data(const QModelIndex& index, int role) const {
    return index.isValid() && index.row() < rows_.size() && role == EntryRole ? rows_[index.row()] : QVariant{};
}
void ReviewRows::rebuild() {
    QVariantList rows; QSet<QString> ids;
    // Loaded report takes precedence for persisted dispositions.
    for (const auto& item : reports_->report().value("findings").toList()) {
        auto source = item.toMap();
        if (source.value("scanId").toString().isEmpty()) source["scanId"] = reports_->report().value("id");
        auto row = normalize(source); ids.insert(row.value("id").toString()); rows.append(row);
    }
    pending_.clear();
    const int first = std::max(0, live_->rowCount() - kMaxLiveRows);
    for (int i = first; i < live_->rowCount(); ++i) {
        const auto row = liveRow(i);
        if (!ids.contains(row.value("id").toString())) rows.append(row);
    }
    beginResetModel();
    rows_ = std::move(rows);
    index_by_id_.clear();
    for (int i = 0; i < rows_.size(); ++i) index_by_id_.insert(rows_[i].toMap().value("id").toString(), i);
    endResetModel();
}
ReviewProxy::ReviewProxy(QAbstractItemModel* source, QObject* parent) : QSortFilterProxyModel(parent) {
    setSourceModel(source); setDynamicSortFilter(true);
    connect(this, &QAbstractItemModel::modelReset, this, &ReviewProxy::changed);
    connect(this, &QAbstractItemModel::rowsInserted, this, &ReviewProxy::changed);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &ReviewProxy::changed);
    sort(0);
}
QVariantMap ReviewProxy::entry(const QModelIndex& index) const {
    const auto roles = sourceModel()->roleNames();
    QVariantMap row;
    for (auto it = roles.begin(); it != roles.end(); ++it) {
        const auto value = sourceModel()->data(index, it.key());
        if (it.value() == "entry") return value.toMap();
        row[QString::fromUtf8(it.value())] = value;
    }
    return row;
}
QVariantMap ReviewProxy::get(int index) const {
    return index >= 0 && index < rowCount() ? entry(mapToSource(this->index(index, 0))) : QVariantMap{};
}
void ReviewProxy::setQuery(const QString& text) { if (query_ == text) return; query_ = text; invalidateFilter(); emit changed(); }
void ReviewProxy::setSeverity(const QString& text) { if (severity_ == text) return; severity_ = text; invalidateFilter(); emit changed(); }
void ReviewProxy::setScanId(const QString& text) { if (scan_id_ == text) return; scan_id_ = text; invalidateFilter(); emit changed(); }
void ReviewProxy::orderBy(const QString& key, bool descending) { sort_key_ = key; invalidate(); sort(0, descending ? Qt::DescendingOrder : Qt::AscendingOrder); }
bool ReviewProxy::filterAcceptsRow(int row, const QModelIndex& parent) const {
    const auto value = entry(sourceModel()->index(row, 0, parent));
    if (!severity_.isEmpty() && value.value("severity") != severity_) return false;
    if (!scan_id_.isEmpty() && value.value("scanId") != scan_id_) return false;
    if (query_.trimmed().isEmpty()) return true;
    QStringList strings;
    for (auto it = value.begin(); it != value.end(); ++it) strings << it.value().toString();
    return strings.join(' ').contains(query_.trimmed(), Qt::CaseInsensitive);
}
bool ReviewProxy::lessThan(const QModelIndex& left, const QModelIndex& right) const {
    const auto a = entry(left).value(sort_key_), b = entry(right).value(sort_key_);
    if (sort_key_ == "priority") return a.toInt() < b.toInt();
    return QString::localeAwareCompare(a.toString(), b.toString()) < 0;
}
UiState::UiState(bool persist, QAbstractListModel* files, QAbstractListModel* findings, InvestigationController* reports, QObject* parent)
    : QObject(parent), persist_(persist), review_rows_(findings, reports, this), directories_(files, this), files_(files, this), findings_(&review_rows_, this) {
    if (persist_) {
        reduced_motion_ = QSettings().value("appearance/reducedMotion", false).toBool();
        compact_density_ = QSettings().value("appearance/compactDensity", false).toBool();
        start_paused_ = QSettings().value("scan/startPaused", false).toBool();
        reuse_hashes_ = QSettings().value("performance/reuseHashes", true).toBool();
        max_hash_workers_ = std::clamp(QSettings().value("performance/maxHashWorkers", 0).toInt(), 0, kMaxWorkerSetting);
    }
    findings_.orderBy("priority");
    // Watchdog: if this timer fires much later than scheduled, the UI thread was blocked.
    heartbeat_.setInterval(kHeartbeatMs);
    connect(&heartbeat_, &QTimer::timeout, this, [this] {
        const auto late = int(heartbeat_clock_.restart()) - kHeartbeatMs;
        if (late < kStallMs) return;
        ++ui_stalls_;
        longest_stall_ms_ = std::max(longest_stall_ms_, late);
        qInfo().noquote() << "UI thread stalled for" << late << "ms";
        emit stallsChanged();
    });
    heartbeat_clock_.start();
    heartbeat_.start();
}
void UiState::setReuseHashes(bool value) {
    if (reuse_hashes_ == value) return;
    reuse_hashes_ = value;
    if (persist_) QSettings().setValue("performance/reuseHashes", value);
    emit preferencesChanged();
}
void UiState::setMaxHashWorkers(int value) {
    value = std::clamp(value, 0, kMaxWorkerSetting);
    if (max_hash_workers_ == value) return;
    max_hash_workers_ = value;
    if (persist_) QSettings().setValue("performance/maxHashWorkers", value);
    emit preferencesChanged();
}
void UiState::refreshSystem(const QString& target) {
    const auto profile = detectSystemProfile(target);
    const auto plan = plan_resources(profile, WorkPriority::foreground, {static_cast<unsigned>(max_hash_workers_)});
    system_ = {{"logicalCores", profile.logical_cores}, {"physicalCores", profile.physical_cores},
               {"totalRam", QVariant::fromValue<qulonglong>(profile.total_ram_bytes)},
               {"freeRam", QVariant::fromValue<qulonglong>(profile.free_ram_bytes)},
               {"onBattery", profile.on_battery}, {"batterySaver", profile.battery_saver},
               {"disk", diskKindLabel(profile.target_disk)}, {"target", target},
               {"hashWorkers", plan.hash_workers}, {"queue", plan.queue_capacity},
               {"reason", QString::fromStdString(plan.reason)}, {"gpus", detectGraphicsAdapters()}};
    emit systemChanged();
}
void UiState::setReducedMotion(bool value) {
    if (reduced_motion_ == value) return;
    reduced_motion_ = value;
    if (persist_) QSettings().setValue("appearance/reducedMotion", value);
    emit preferencesChanged();
}
void UiState::setCompactDensity(bool value) {
    if (compact_density_ == value) return;
    compact_density_ = value;
    if (persist_) QSettings().setValue("appearance/compactDensity", value);
    emit preferencesChanged();
}
void UiState::setStartPaused(bool value) {
    if (start_paused_ == value) return;
    start_paused_ = value;
    if (persist_) QSettings().setValue("scan/startPaused", value);
    emit preferencesChanged();
}
void UiState::copyText(const QString& text) {
    if (text.isEmpty()) return;
    if (auto* clipboard = QGuiApplication::clipboard()) { clipboard->setText(text); emit copied(); }
}
void UiState::resetPreferences() { setReducedMotion(false); setCompactDensity(false); setStartPaused(false); setReuseHashes(true); setMaxHashWorkers(0); }
}

