#pragma once
#include "app/cleanup_scan.hpp"
#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QThread>
#include <QVariantMap>
#include <atomic>
#include <optional>
#include <vector>

namespace zeroday {
class ElevationState;

// Caches view (PLAN.md §9): one row per catalog rule with the user's selection.
// Defaults follow the tier; report_only, skipped and empty rules can't be selected.
class CleanupRuleModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong selectedCount READ selectedCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedBytes READ selectedBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong measuredBytes READ measuredBytes NOTIFY summaryChanged)
public:
    enum Role { IdRole = Qt::UserRole + 1, AppRole, GroupRole, TierRole, StateRole, ReasonRole, FilesRole, BytesRole, OnDiskRole,
                OldestRole, NewestRole, RecentFilesRole, RecentBytesRole, ProtectedRole, PlaceholdersRole, LinksRole, RootsRole, ProcessesRole,
                VerifiedRole, ProvenanceRole, GuidanceRole, SelectedRole, SelectableRole };
    explicit CleanupRuleModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<CleanupRuleResult> rules);
    // Empty string on success, otherwise why the change was refused.
    Q_INVOKABLE QString setSelected(int row, bool selected);
    Q_INVOKABLE void clearSelection();
    [[nodiscard]] bool selectable(int row) const;
    [[nodiscard]] bool isSelected(int row) const { return row >= 0 && row < static_cast<int>(selected_.size()) && selected_[static_cast<std::size_t>(row)]; }
    [[nodiscard]] const QList<CleanupRuleResult>& results() const { return rules_; }
    // Selected, selectable rules (batch removal, M19).
    [[nodiscard]] QList<CleanupRuleResult> selectedRules() const;
    qulonglong selectedCount() const;
    qulonglong selectedBytes() const;
    qulonglong measuredBytes() const;

signals:
    void summaryChanged();

private:
    QList<CleanupRuleResult> rules_;
    std::vector<bool> selected_;
};

// History and logs views: one row per file, filtered in C++. Nothing is pre-selected;
// this app's current log and files of a running app are never selectable.
class CleanupItemModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong totalCount READ totalCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong totalBytes READ totalBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownCount READ shownCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownBytes READ shownBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedCount READ selectedCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedBytes READ selectedBytes NOTIFY summaryChanged)
    Q_PROPERTY(QStringList apps READ apps NOTIFY summaryChanged)
    Q_PROPERTY(int olderThanDays READ olderThanDays NOTIFY summaryChanged)
public:
    enum Role { PathRole = Qt::UserRole + 1, NameRole, AppRole, GroupRole, FolderRole, TierRole, SizeRole, ModifiedRole,
                AgeDaysRole, SelectedRole, SelectableRole, BlockedRole, CurrentLogRole, AppRunningRole, ReportOnlyRole };
    explicit CleanupItemModel(int defaultOlderThanDays, QObject* parent = nullptr)
        : QAbstractListModel(parent), older_than_days_(defaultOlderThanDays) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<CleanupItem> items, qint64 nowSecs);
    // group: "" or windows/apps/zeroday; app: "" or an app name; minimumMiB 0 = any.
    Q_INVOKABLE void setFilter(const QString& group, const QString& app, int olderThanDays, int minimumMiB, const QString& text);
    Q_INVOKABLE QString setSelected(int row, bool selected);
    // Selects every selectable row the filters show; returns how many were added.
    Q_INVOKABLE int selectAllShown();
    Q_INVOKABLE void clearSelection();
    [[nodiscard]] QString blockedReason(int item) const;
    // Selected items that are still selectable (batch removal, M19).
    [[nodiscard]] QList<CleanupItem> selectedItems() const;
    qulonglong totalCount() const { return static_cast<qulonglong>(items_.size()); }
    qulonglong totalBytes() const;
    qulonglong shownCount() const { return static_cast<qulonglong>(visible_.size()); }
    qulonglong shownBytes() const;
    qulonglong selectedCount() const;
    qulonglong selectedBytes() const;
    QStringList apps() const;
    int olderThanDays() const { return older_than_days_; }

signals:
    void summaryChanged();

private:
    bool matches(const CleanupItem& item) const;
    void rebuild();
    QList<CleanupItem> items_;
    std::vector<bool> selected_;
    std::vector<int> visible_;
    qint64 now_secs_ = 0;
    QString group_, app_, text_;
    int older_than_days_ = 0;
    quint64 minimum_bytes_ = 0;
};

class CleanupController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(int catalogVersion READ catalogVersion CONSTANT)
    Q_PROPERTY(int ruleCount READ ruleCount CONSTANT)
    Q_PROPERTY(QStringList catalogIssues READ catalogIssues CONSTANT)
    Q_PROPERTY(QString currentLog READ currentLog CONSTANT)
    Q_PROPERTY(QObject* rules READ rules CONSTANT)
    Q_PROPERTY(QObject* history READ history CONSTANT)
    Q_PROPERTY(QObject* logs READ logs CONSTANT)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY resultChanged)
public:
    CleanupController(QString appDataFolder, ElevationState* elevation, QObject* parent = nullptr);
    ~CleanupController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return has_result_; }
    QString status() const { return status_; }
    QString asOf() const;
    int catalogVersion() const { return catalog_.version; }
    int ruleCount() const { return static_cast<int>(catalog_.rules.size()); }
    QStringList catalogIssues() const { return catalog_issues_; }
    QString currentLog() const;
    QObject* rules() { return &rules_; }
    QObject* history() { return &history_; }
    QObject* logs() { return &logs_; }
    CleanupRuleModel& ruleModel() { return rules_; }
    CleanupItemModel& historyModel() { return history_; }
    CleanupItemModel& logModel() { return logs_; }
    QVariantMap summary() const { return summary_; }

    // Starts a read-only measurement of every catalog rule. False when busy or the catalog is invalid.
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel() { cancel_ = true; }
    // Shows a listed file or folder in File Explorer; never opens or runs it.
    Q_INVOKABLE bool reveal(const QString& path);

    // Tests: point the scan at fixture folders, a fake process list and a fake Recycle Bin.
    void setTestEnvironment(CleanupEnvironment environment) { test_environment_ = std::move(environment); }
    // Tests: replace the built-in catalog.
    void setCatalog(cleanup::Catalog catalog) { catalog_ = std::move(catalog); catalog_issues_.clear(); }
    // Tests: show a prepared result without reading the disk.
    void adoptResult(CleanupScanResult result);
    void waitForIdle();

signals:
    void changed();
    void resultChanged();
    void finished(bool complete, const QString& summary);

private:
    QString app_data_;
    ElevationState* elevation_ = nullptr;
    cleanup::Catalog catalog_;
    QStringList catalog_issues_;
    std::optional<CleanupEnvironment> test_environment_;
    CleanupRuleModel rules_;
    CleanupItemModel history_;
    CleanupItemModel logs_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    bool has_result_ = false;
    QString status_, current_log_;
    QDateTime finished_at_;
    QVariantMap summary_;
};

} // namespace zeroday
