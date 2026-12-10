#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QElapsedTimer>
#include <QTimer>
#include <QVariantMap>
#include <QVector>
namespace zeroday {
class InvestigationController;
class DirectoryTreeModel final : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, FileCountRole };
    explicit DirectoryTreeModel(QAbstractItemModel* files, QObject* parent = nullptr);
    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& = {}) const override { return 1; }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
private:
    struct Node { QString name, path; int parent = -1, files = 0; QVector<int> children; };
    int nodeFor(const QModelIndex& index) const;
    void rebuild();
    QAbstractItemModel* files_;
    QTimer rebuild_timer_;
    QVector<Node> nodes_;
};
// Bounded presentation adapter. It never reads files or performs database queries.
class ReviewRows final : public QAbstractListModel {
    Q_OBJECT
public:
    enum { EntryRole = Qt::UserRole + 1 };
    explicit ReviewRows(QAbstractListModel* live, InvestigationController* reports, QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(rows_.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{EntryRole, "entry"}}; }
    static QVariantMap normalize(QVariantMap row);
    // Rows waiting to be shown; flushed together so a fast scan never floods the UI thread.
    int pendingRows() const { return static_cast<int>(pending_.size()); }
    void flushPending();
private:
    void rebuild();
    QVariantMap liveRow(int row) const;
    void updateLiveRows(int first, int last);
    QAbstractListModel* live_;
    InvestigationController* reports_;
    QTimer rebuild_, flush_;
    QVariantList rows_;
    QHash<QString, int> index_by_id_;
    QList<QVariantMap> pending_;
};
class ReviewProxy final : public QSortFilterProxyModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QString severity READ severity WRITE setSeverity NOTIFY changed)
    Q_PROPERTY(QString scanId READ scanId WRITE setScanId NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    explicit ReviewProxy(QAbstractItemModel* source, QObject* parent = nullptr);
    QString query() const { return query_; }
    QString severity() const { return severity_; }
    QString scanId() const { return scan_id_; }
    int count() const { return rowCount(); }
    void setQuery(const QString& text);
    void setSeverity(const QString& text);
    void setScanId(const QString& text);
    Q_INVOKABLE void orderBy(const QString& key, bool descending = false);
    Q_INVOKABLE QVariantMap get(int index) const;
signals:
    void changed();
protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
private:
    QVariantMap entry(const QModelIndex& index) const;
    QString query_, severity_, scan_id_, sort_key_ = "path";
};
class UiState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* files READ files CONSTANT)
    Q_PROPERTY(QObject* findings READ findings CONSTANT)
    Q_PROPERTY(QObject* directories READ directories CONSTANT)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY preferencesChanged)
    Q_PROPERTY(bool compactDensity READ compactDensity WRITE setCompactDensity NOTIFY preferencesChanged)
    Q_PROPERTY(bool startPaused READ startPaused WRITE setStartPaused NOTIFY preferencesChanged)
    Q_PROPERTY(bool reuseHashes READ reuseHashes WRITE setReuseHashes NOTIFY preferencesChanged)
    Q_PROPERTY(int maxHashWorkers READ maxHashWorkers WRITE setMaxHashWorkers NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap system READ system NOTIFY systemChanged)
    Q_PROPERTY(int uiStalls READ uiStalls NOTIFY stallsChanged)
    Q_PROPERTY(int longestStallMs READ longestStallMs NOTIFY stallsChanged)
public:
    UiState(bool persist, QAbstractListModel* files, QAbstractListModel* findings, InvestigationController* reports, QObject* parent);
    QObject* files() { return &files_; }
    QObject* findings() { return &findings_; }
    QObject* directories() { return &directories_; }
    bool reducedMotion() const { return reduced_motion_; }
    bool compactDensity() const { return compact_density_; }
    void setCompactDensity(bool value);
    bool startPaused() const { return start_paused_; }
    void setReducedMotion(bool value);
    void setStartPaused(bool value);
    bool reuseHashes() const { return reuse_hashes_; }
    void setReuseHashes(bool value);
    int maxHashWorkers() const { return max_hash_workers_; }
    void setMaxHashWorkers(int value);
    QVariantMap system() const { return system_; }
    int uiStalls() const { return ui_stalls_; }
    int longestStallMs() const { return longest_stall_ms_; }
    // Reads CPU/RAM/disk/power/GPU facts for the target drive and the resulting plan.
    Q_INVOKABLE void refreshSystem(const QString& target);
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void resetPreferences();
signals:
    void preferencesChanged();
    void copied();
    void systemChanged();
    void stallsChanged();
private:
    bool persist_, reduced_motion_ = false, compact_density_ = false, start_paused_ = false, reuse_hashes_ = true;
    int max_hash_workers_ = 0;
    QVariantMap system_;
    QTimer heartbeat_;
    QElapsedTimer heartbeat_clock_;
    int ui_stalls_ = 0, longest_stall_ms_ = 0;
    ReviewRows review_rows_;
    DirectoryTreeModel directories_;
    ReviewProxy files_, findings_;
};
}

