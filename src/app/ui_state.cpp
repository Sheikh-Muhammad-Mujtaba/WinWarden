#include "app/ui_state.hpp"
#include "app/investigation_controller.hpp"
#include <QClipboard>
#include <QGuiApplication>
#include <QSettings>
#include <QSet>
namespace zeroday {
QVariantMap ReviewRows::normalize(QVariantMap row) {
    if (row.value("path").toString().isEmpty()) row["path"] = row.value("filePath", row.value("location"));
    if (row.value("sha256").toString().isEmpty()) row["sha256"] = row.value("fileSha256");
    if (row.value("rule").toString().isEmpty()) row["rule"] = row.value("ruleId", row.value("indicator"));
    // Review priorities, not CVSS scores or claims that the artifact executed.
    const auto verdict = row.value("verdict").toString();
    const auto evidence = row.value("evidence").toString();
    // "Trusted" is the user's disposition; it never outranks a published indicator match.
    const bool trusted = row.value("trusted").toBool() && !row.value("trustConflict").toBool();
    const QString severity = verdict == "known_malicious" || evidence == "known_malicious_hash" ? "High"
                           : trusted ? "Trusted"
                           : verdict == "benign" || row.value("tier") == "heuristic-info" ? "Info" : "Medium";
    row["severity"] = severity;
    row["priority"] = severity == "High" ? 1 : severity == "Medium" ? 2 : severity == "Info" ? 4 : 5;
    row["localFile"] = row.value("artifactKind") == "local_file" ||
        (!row.value("sha256").toString().isEmpty() && row.contains("path") && !row.contains("location"));
    return row;
}
ReviewRows::ReviewRows(QAbstractListModel* live, InvestigationController* reports, QObject* parent)
    : QAbstractListModel(parent), live_(live), reports_(reports) {
    update_.setSingleShot(true); update_.setInterval(50);
    auto schedule = [this] { if (!update_.isActive()) update_.start(); };
    connect(live_, &QAbstractItemModel::rowsInserted, this, schedule);
    connect(live_, &QAbstractItemModel::modelReset, this, schedule);
    connect(live_, &QAbstractItemModel::dataChanged, this, schedule);
    connect(reports_, &InvestigationController::reportChanged, this, schedule);
    connect(&update_, &QTimer::timeout, this, &ReviewRows::rebuild);
}
QVariant ReviewRows::data(const QModelIndex& index, int role) const {
    return index.isValid() && index.row() < rows_.size() && role == EntryRole ? rows_[index.row()] : QVariant{};
}
void ReviewRows::rebuild() {
    QVariantList rows; QSet<QString> ids;
    // Loaded report takes precedence for persisted dispositions.
    for (const auto& item : reports_->report().value("findings").toList()) {
        auto row = normalize(item.toMap()); ids.insert(row.value("id").toString()); rows.append(row);
    }
    const auto roles = live_->roleNames();
    for (int i = 0; i < live_->rowCount(); ++i) {
        QVariantMap row;
        for (auto it = roles.begin(); it != roles.end(); ++it) row[QString::fromUtf8(it.value())] = live_->data(live_->index(i), it.key());
        if (!ids.contains(row.value("id").toString())) rows.append(normalize(row));
    }
    beginResetModel(); rows_ = std::move(rows); endResetModel();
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
void ReviewProxy::orderBy(const QString& key, bool descending) { sort_key_ = key; invalidate(); sort(0, descending ? Qt::DescendingOrder : Qt::AscendingOrder); }
bool ReviewProxy::filterAcceptsRow(int row, const QModelIndex& parent) const {
    const auto value = entry(sourceModel()->index(row, 0, parent));
    if (!severity_.isEmpty() && value.value("severity") != severity_) return false;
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
    : QObject(parent), persist_(persist), review_rows_(findings, reports, this), files_(files, this), findings_(&review_rows_, this) {
    if (persist_) {
        reduced_motion_ = QSettings().value("appearance/reducedMotion", false).toBool();
        start_paused_ = QSettings().value("scan/startPaused", false).toBool();
    }
    findings_.orderBy("priority");
}
void UiState::setReducedMotion(bool value) {
    if (reduced_motion_ == value) return;
    reduced_motion_ = value;
    if (persist_) QSettings().setValue("appearance/reducedMotion", value);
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
void UiState::resetPreferences() { setReducedMotion(false); setStartPaused(false); }
}

