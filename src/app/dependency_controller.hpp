#pragma once
#include "app/dependency_scan.hpp"
#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <vector>

namespace zeroday {

// Dependency folders with the user's keep/remove marks (PLAN.md §11). The marks
// live here, never in QML. Nothing is pre-selected; installed-app folders are never
// selectable and folders outside a recognizable project are only selected one by one.
class DependencyFolderModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong totalCount READ totalCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong totalBytes READ totalBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownCount READ shownCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownBytes READ shownBytes NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedCount READ selectedCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong selectedBytes READ selectedBytes NOTIFY summaryChanged)
    Q_PROPERTY(QStringList drives READ drives NOTIFY summaryChanged)
public:
    enum Role { PathRole = Qt::UserRole + 1, ProjectRole, KindRole, ManagerRole, LockfilesRole, ManifestRole, FilesRole,
                BytesRole, OnDiskRole, HardLinksRole, SharedRole, LinksRole, UnreadableRole, PlaceholdersRole, LastActivityRole,
                AgeDaysRole, WarningsRole, SelectableRole, NeedsTickRole, SelectedRole, RegeneratedByRole, PartialRole };
    enum Sort { by_size, by_age, by_path };
    explicit DependencyFolderModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<DependencyFolderInfo> folders, qint64 nowSecs);
    // drive: "" or "C:"; kind: "" all, "node_modules" or "extras"; olderThanDays/minimumMiB 0 = any.
    Q_INVOKABLE void setFilter(const QString& drive, const QString& text, int olderThanDays, int minimumMiB, const QString& kind);
    Q_INVOKABLE void setSort(int sort);
    // Empty string on success, otherwise why the change was refused.
    Q_INVOKABLE QString setSelected(int row, bool selected);
    // Selects every shown folder inside a recognizable project; returns how many were added.
    Q_INVOKABLE int selectAllShown();
    Q_INVOKABLE void clearSelection();
    [[nodiscard]] QString refusal(int item) const;
    // Folders marked for removal that are still selectable (batch removal, M19).
    [[nodiscard]] QList<DependencyFolderInfo> selectedFolders() const;
    qulonglong totalCount() const { return static_cast<qulonglong>(folders_.size()); }
    qulonglong totalBytes() const;
    qulonglong shownCount() const { return static_cast<qulonglong>(visible_.size()); }
    qulonglong shownBytes() const;
    qulonglong selectedCount() const;
    qulonglong selectedBytes() const;
    QStringList drives() const;

signals:
    void summaryChanged();

private:
    bool matches(const DependencyFolderInfo& folder) const;
    void rebuild();
    QList<DependencyFolderInfo> folders_;
    std::vector<bool> selected_;
    std::vector<int> visible_;
    qint64 now_secs_ = 0;
    QString drive_, text_, kind_;
    int older_than_days_ = 0;
    quint64 minimum_bytes_ = 0;
    Sort sort_ = by_size;
};

class DependencyController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(QObject* folders READ folders CONSTANT)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY resultChanged)
    Q_PROPERTY(QVariantList coverage READ coverage NOTIFY resultChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY resultChanged)
    Q_PROPERTY(bool includeExtras READ includeExtras WRITE setIncludeExtras NOTIFY optionsChanged)
public:
    explicit DependencyController(QObject* parent = nullptr);
    ~DependencyController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return has_result_; }
    QString status() const { return status_; }
    QString progressText() const;
    QString asOf() const;
    QObject* folders() { return &model_; }
    DependencyFolderModel& model() { return model_; }
    QVariantMap summary() const { return summary_; }
    QVariantList coverage() const { return coverage_; }
    QVariantList problems() const { return problems_; }
    bool includeExtras() const { return include_extras_; }
    void setIncludeExtras(bool value);

    // Starts a read-only search of the given folders or drive roots. False when busy or invalid.
    Q_INVOKABLE bool start(const QStringList& roots);
    Q_INVOKABLE void cancel() { cancel_ = true; }
    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
    // Shows a listed folder in File Explorer; never opens or runs anything in it.
    Q_INVOKABLE bool reveal(const QString& path);

    void waitForIdle();
    // Tests: shows a prepared result without reading the disk.
    void adoptResult(DependencyScanResult result);

signals:
    void changed();
    void progressChanged();
    void resultChanged();
    void optionsChanged();
    void finished(bool complete, const QString& summary);

private:
    DependencyFolderModel model_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    bool has_result_ = false;
    bool include_extras_ = false;
    QString status_;
    quint64 searched_ = 0, found_ = 0;
    QDateTime finished_at_;
    QVariantMap summary_;
    QVariantList coverage_, problems_;
};

} // namespace zeroday
