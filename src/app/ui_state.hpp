#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <QVariantMap>
namespace zeroday {
class InvestigationController;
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
private:
    void rebuild();
    QAbstractListModel* live_;
    InvestigationController* reports_;
    QTimer update_;
    QVariantList rows_;
};
class ReviewProxy final : public QSortFilterProxyModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QString severity READ severity WRITE setSeverity NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    explicit ReviewProxy(QAbstractItemModel* source, QObject* parent = nullptr);
    QString query() const { return query_; }
    QString severity() const { return severity_; }
    int count() const { return rowCount(); }
    void setQuery(const QString& text);
    void setSeverity(const QString& text);
    Q_INVOKABLE void orderBy(const QString& key, bool descending = false);
    Q_INVOKABLE QVariantMap get(int index) const;
signals:
    void changed();
protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
private:
    QVariantMap entry(const QModelIndex& index) const;
    QString query_, severity_, sort_key_ = "path";
};
class UiState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* files READ files CONSTANT)
    Q_PROPERTY(QObject* findings READ findings CONSTANT)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY preferencesChanged)
    Q_PROPERTY(bool startPaused READ startPaused WRITE setStartPaused NOTIFY preferencesChanged)
public:
    UiState(bool persist, QAbstractListModel* files, QAbstractListModel* findings, InvestigationController* reports, QObject* parent);
    QObject* files() { return &files_; }
    QObject* findings() { return &findings_; }
    bool reducedMotion() const { return reduced_motion_; }
    bool startPaused() const { return start_paused_; }
    void setReducedMotion(bool value);
    void setStartPaused(bool value);
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void resetPreferences();
signals:
    void preferencesChanged();
    void copied();
private:
    bool persist_, reduced_motion_ = false, start_paused_ = false;
    ReviewRows review_rows_;
    ReviewProxy files_, findings_;
};
}

