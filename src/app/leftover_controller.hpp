#pragma once
#include "app/leftover_scan.hpp"
#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <optional>
#include <vector>

namespace zeroday {

// Leftover candidates with the user's keep/remove marks (PLAN.md §16). The marks
// live here, never in QML. Nothing is pre-selected; protected items (a running
// program's folder) can never be selected. Marking removes nothing.
class LeftoverModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong totalCount READ totalCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownCount READ shownCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownBytes READ shownBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedCount READ selectedCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedBytes READ selectedBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedRegistry READ selectedRegistry NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedLow READ selectedLow NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong highCount READ countOf NOTIFY summaryChanged)
public:
    enum Role { KindRole = Qt::UserRole + 1, LocationRole, NameRole, PathRole, ConfidenceRole, ReasonsRole, MatchedRole, FilesRole,
                BytesRole, OnDiskRole, ModifiedRole, PartialRole, SelectableRole, SelectedRole, ProtectedRole, RegistryRole,
                FolderRole, BlockedRole };
    explicit LeftoverModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<LeftoverItem> items);
    // kind: "" all, "folder", "registry" (keys, uninstall and startup entries); confidence: "" all, "high", "medium", "low".
    Q_INVOKABLE void setFilter(const QString& kind, const QString& confidence, const QString& text);
    // Empty string on success, otherwise why the change was refused.
    Q_INVOKABLE QString setSelected(int row, bool selected);
    // Marks every shown High-confidence item; Medium and Low are only ever marked one by one.
    Q_INVOKABLE int selectHighShown();
    Q_INVOKABLE void clearSelection();
    [[nodiscard]] QString refusal(int item) const;
    // Items marked for removal that are still selectable (batch removal, M19).
    [[nodiscard]] QList<LeftoverItem> selectedItems() const;
    qulonglong totalCount() const { return static_cast<qulonglong>(items_.size()); }
    qulonglong shownCount() const { return static_cast<qulonglong>(visible_.size()); }
    qulonglong shownBytes() const;
    qulonglong selectedCount() const;
    qulonglong selectedBytes() const;
    qulonglong selectedRegistry() const;
    qulonglong selectedLow() const;
    qulonglong countOf() const;  // High-confidence items

signals:
    void summaryChanged();

private:
    bool matches(const LeftoverItem& item) const;
    void rebuild();
    QList<LeftoverItem> items_;
    std::vector<bool> selected_;
    std::vector<int> visible_;
    QString kind_, confidence_, text_;
};

class LeftoverController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(QObject* items READ items CONSTANT)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY resultChanged)
    Q_PROPERTY(QVariantList coverage READ coverage NOTIFY resultChanged)
    Q_PROPERTY(QVariantMap history READ history NOTIFY resultChanged)
public:
    explicit LeftoverController(QObject* parent = nullptr);
    ~LeftoverController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return has_result_; }
    QString status() const { return status_; }
    QString progressText() const { return busy() ? progress_ : QString(); }
    QString asOf() const;
    QObject* items() { return &model_; }
    LeftoverModel& model() { return model_; }
    QVariantMap summary() const { return summary_; }
    QVariantList coverage() const { return coverage_; }
    // Installed-app history used to recognise uninstalled apps: {recorded, gone, since, available}.
    QVariantMap history() const { return history_; }
    void setDatabase(const QString& path) { database_ = path; }
    // Forgets the installed-app history (retention control). Not while a search runs.
    Q_INVOKABLE QString clearHistory();

    // Starts the read-only inventory and search. False when busy.
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel() { cancel_ = true; }
    // Shows a listed folder in File Explorer; never opens or runs anything in it.
    Q_INVOKABLE bool reveal(const QString& path);

    void waitForIdle();
    // Tests: replace the system sources with fixtures.
    void setTestEnvironment(LeftoverEnvironment environment) { test_environment_ = std::move(environment); }
    // Tests: shows a prepared result without reading the system.
    void adoptResult(LeftoverScanResult result);

signals:
    void changed();
    void resultChanged();
    void finished(bool complete, const QString& summary);

private:
    LeftoverModel model_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    std::optional<LeftoverEnvironment> test_environment_;
    bool has_result_ = false;
    QString status_, progress_;
    QDateTime finished_at_;
    QVariantMap summary_;
    QVariantList coverage_;
    QVariantMap history_;
    QString database_;
};

} // namespace zeroday
