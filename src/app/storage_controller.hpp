#pragma once
#include "core/storage_usage.hpp"
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <atomic>
#include <memory>

namespace zeroday {

// Storage usage page (PLAN.md §19): a read-only, metadata-only walk of one
// folder or drive on a worker thread. Results stay in memory for this session;
// every list exposed to QML is bounded (largest 500 files, 200 per group).
class StorageController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString root READ root NOTIFY changed)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY resultChanged)
    Q_PROPERTY(QVariantList buckets READ buckets NOTIFY resultChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    Q_PROPERTY(QString fileGroup READ fileGroup WRITE setFileGroup NOTIFY filesChanged)
    Q_PROPERTY(QString fileGroupLabel READ fileGroupLabel NOTIFY filesChanged)
    Q_PROPERTY(int olderThanDays READ olderThanDays WRITE setOlderThanDays NOTIFY filesChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filesChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList largestFolders READ largestFolders NOTIFY resultChanged)
    Q_PROPERTY(QVariantList smallFileFolders READ smallFileFolders NOTIFY resultChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY resultChanged)
public:
    explicit StorageController(QObject* parent = nullptr);
    ~StorageController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return static_cast<bool>(result_); }
    QString status() const { return status_; }
    QString root() const { return root_; }
    QString asOf() const;
    QVariantMap summary() const { return summary_; }
    QVariantList categories() const { return categories_; }
    QVariantList buckets() const { return buckets_; }
    QVariantList files() const { return files_; }
    QString fileGroup() const { return file_group_; }
    QString fileGroupLabel() const;
    int olderThanDays() const { return older_than_days_; }
    QString query() const { return query_; }
    QVariantList folders() const { return folders_; }
    QVariantList breadcrumb() const { return breadcrumb_; }
    QVariantList largestFolders() const { return largest_folders_; }
    QVariantList smallFileFolders() const { return small_file_folders_; }
    QVariantList problems() const { return problems_; }

    // Starts a walk of `root` (a folder or a drive such as "C:/"). False when busy or invalid.
    Q_INVOKABLE bool start(const QString& root);
    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
    Q_INVOKABLE void cancel() { cancel_ = true; }
    // "" = largest overall, "category:<name>" or "bucket:<0-4>".
    void setFileGroup(const QString& group);
    void setOlderThanDays(int days);
    void setQuery(const QString& query);
    Q_INVOKABLE void openFolder(int index);
    Q_INVOKABLE void openParent();
    // Shows a listed file or folder in File Explorer; never opens or runs it.
    Q_INVOKABLE bool reveal(const QString& path);

    // Tests: shows a prepared result without walking the disk.
    void adoptResult(std::shared_ptr<storage::Analyzer> result, const QString& root, qint64 elapsedMs);
    void waitForIdle();

signals:
    void changed();
    void resultChanged();
    void filesChanged();
    void foldersChanged();
    void finished(bool complete, const QString& summary);

private:
    void rebuildFiles();
    void rebuildFolders();
    QVariantMap folderRow(std::uint32_t index) const;

    std::shared_ptr<storage::Analyzer> result_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    QString status_, root_, file_group_, query_;
    QDateTime finished_at_;
    int older_than_days_ = 0;
    std::uint32_t current_folder_ = 0;
    QVariantMap summary_;
    QVariantList categories_, buckets_, files_, folders_, breadcrumb_, largest_folders_, small_file_folders_, problems_;
};

} // namespace zeroday
