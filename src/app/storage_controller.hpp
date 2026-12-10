#pragma once
#include "core/storage_usage.hpp"
#include <QDateTime>
#include <QHash>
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
    // "size" (largest first, default), "oldest", "newest" or "name".
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY filesChanged)
    Q_PROPERTY(qulonglong minimumBytes READ minimumBytes WRITE setMinimumBytes NOTIFY filesChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList largestFolders READ largestFolders NOTIFY resultChanged)
    Q_PROPERTY(QVariantList smallFileFolders READ smallFileFolders NOTIFY resultChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY resultChanged)
    Q_PROPERTY(QVariantList skipped READ skipped NOTIFY resultChanged)
    Q_PROPERTY(QVariantList emptyFolders READ emptyFolders NOTIFY resultChanged)
    Q_PROPERTY(int pickedCount READ pickedCount NOTIFY picksChanged)
    Q_PROPERTY(qulonglong pickedBytes READ pickedBytes NOTIFY picksChanged)
    Q_PROPERTY(int pickRevision READ pickRevision NOTIFY picksChanged)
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
    QString sortBy() const { return sort_by_; }
    qulonglong minimumBytes() const { return minimum_bytes_; }
    void setSortBy(const QString& sort);
    void setMinimumBytes(qulonglong bytes);
    QVariantList folders() const { return folders_; }
    QVariantList breadcrumb() const { return breadcrumb_; }
    QVariantList largestFolders() const { return largest_folders_; }
    QVariantList smallFileFolders() const { return small_file_folders_; }
    QVariantList problems() const { return problems_; }
    // Windows, installed-program and system-data folders that were not entered (bounded).
    QVariantList skipped() const { return skipped_; }
    // Read-only list of folders with no files below them (outermost only, bounded).
    QVariantList emptyFolders() const { return empty_folders_; }
    int pickedCount() const { return static_cast<int>(picks_.size()); }
    qulonglong pickedBytes() const;

    // Files the user picked for removal (batch removal, M19). Nothing is picked for the user;
    // cloud files and files in protected system locations cannot be picked.
    struct Pick { QString path; quint64 bytes = 0; qint64 modifiedSecs = 0; };
    Q_INVOKABLE QString setPicked(const QString& path, bool picked);
    Q_INVOKABLE void clearPicks();
    Q_INVOKABLE bool isPicked(const QString& path) const { return picks_.contains(path); }
    int pickRevision() const { return pick_revision_; }
    [[nodiscard]] QList<Pick> picks() const { return picks_.values(); }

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
    void picksChanged();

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
    QString sort_by_ = QStringLiteral("size");
    qulonglong minimum_bytes_ = 0;
    int pick_revision_ = 0;
    std::uint32_t current_folder_ = 0;
    QVariantMap summary_;
    QVariantList categories_, buckets_, files_, folders_, breadcrumb_, largest_folders_, small_file_folders_, problems_, skipped_, empty_folders_;
    QHash<QString, Pick> picks_;       // by path
    QHash<QString, Pick> listed_;      // files currently shown, by path
    QHash<QString, QString> blocked_;  // shown files that cannot be picked, with the reason
};

} // namespace zeroday
