#include "app/storage_controller.hpp"
#include "platform/explorer.hpp"
#include "platform/local_paths.hpp"
#include "platform/scan_exclusions.hpp"
#include "platform/storage_walk.hpp"
#include "core/removal_policy.hpp"
#include "response/removal_service.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <algorithm>
#include <utility>


namespace zeroday {
namespace {

constexpr int kLargestFolderRows = 100;
constexpr int kSmallFileFolderRows = 20;
constexpr int kProblemRows = 200;
constexpr int kEmptyFolderRows = 200;
constexpr qint64 kSecondsPerDay = 24 * 60 * 60;

#ifdef Q_OS_WIN
constexpr char kSeparator = '\\';
#else
constexpr char kSeparator = '/';
#endif

QString fromUtf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
QVariant bytes(std::uint64_t value) { return QVariant::fromValue<qulonglong>(value); }

QVariantMap totalsMap(const storage::Totals& totals) {
    return {{"files", bytes(totals.files)}, {"logical", bytes(totals.logical_bytes)}, {"onDisk", bytes(totals.on_disk_bytes)}};
}

QVariantMap summaryMap(const storage::Summary& summary) {
    auto map = totalsMap(summary.total);
    map.insert({{"folders", bytes(summary.folders)}, {"hardLinkDuplicates", bytes(summary.hard_link_duplicates)},
                {"placeholders", bytes(summary.placeholders)}, {"placeholderBytes", bytes(summary.placeholder_logical_bytes)},
                {"linksSkipped", bytes(summary.links_skipped)}, {"unreadable", bytes(summary.unreadable_folders)},
                {"protectedFolders", bytes(summary.protected_folders_skipped)}, {"protectedFiles", bytes(summary.protected_files_skipped)},
                {"protectedFileBytes", bytes(summary.protected_file_bytes)},
                {"cancelled", summary.cancelled}, {"complete", summary.complete()}});
    return map;
}

double share(std::uint64_t part, std::uint64_t whole) { return whole ? static_cast<double>(part) / static_cast<double>(whole) : 0.0; }

// Why a listed file cannot be picked for removal, or empty.
QString blockReason(const QString& path, const storage::FileEntry& entry, const QStringList& protectedRoots) {
    if (entry.placeholder) return QObject::tr("Cloud file not stored on this PC");
    if (entry.category == storage::Category::system) return QObject::tr("System file");
    const auto native = QDir::fromNativeSeparators(path).toStdString();
    for (const auto& root : protectedRoots)
        if (removal::within_root(native, root.toStdString())) return QObject::tr("Protected system or application location");
    return {};
}

} // namespace

StorageController::StorageController(QObject* parent) : QObject(parent) {
    status_ = tr("Choose a drive or folder, then select Start. Only sizes and dates are read; file contents are not opened.");
}

StorageController::~StorageController() {
    cancel_ = true;
    waitForIdle();
}

void StorageController::waitForIdle() {
    if (thread_) thread_->wait();
}

QString StorageController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

bool StorageController::start(const QString& requested) {
    if (thread_) return false;
    const auto root = QDir::cleanPath(QDir::fromNativeSeparators(requested.trimmed()));
    if (root.isEmpty() || !QFileInfo(root).isAbsolute() || !QFileInfo(root).isDir()) {
        status_ = tr("Choose an existing local drive or folder."); emit changed(); return false;
    }
    if (const auto problem = localPathProblem(root); !problem.isEmpty()) {
        status_ = tr("This location cannot be measured: %1").arg(problem); emit changed(); return false;
    }
    auto exclusions = systemScanExclusions();
    if (const auto reason = exclusions.folder_reason(root.toStdString())) {
        status_ = tr("%1 is part of %2 and is never measured, so its files can't be removed by mistake. Choose a drive or another folder.")
                      .arg(QDir::toNativeSeparators(root), fromUtf8(protect::reason_label(*reason)));
        emit changed();
        return false;
    }
    cancel_ = false;
    root_ = root;
    summary_.clear();
    status_ = tr("Measuring %1…").arg(QDir::toNativeSeparators(root));
    auto analyzer = std::make_shared<storage::Analyzer>(QDir::toNativeSeparators(root).toStdString(), kSeparator);
    auto* worker = QThread::create([this, analyzer, root, exclusions = std::move(exclusions)] {
        QElapsedTimer clock;
        clock.start();
        walkStorage(root, *analyzer, cancel_, [this](const storage::Summary& progress, const QString& folder) {
            const auto map = summaryMap(progress);
            QMetaObject::invokeMethod(this, [this, map, folder] {
                summary_ = map;
                if (!folder.isEmpty()) status_ = tr("Measuring %1").arg(QDir::toNativeSeparators(folder));
                emit changed();
            }, Qt::QueuedConnection);
        }, exclusions);
        const auto elapsed = clock.elapsed();
        QMetaObject::invokeMethod(this, [this, analyzer, root, elapsed] { adoptResult(analyzer, root, elapsed); }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); });
    emit changed();
    worker->start(QThread::LowPriority);
    return true;
}

void StorageController::adoptResult(std::shared_ptr<storage::Analyzer> result, const QString& root, qint64 elapsedMs) {
    result_ = std::move(result);
    root_ = root;
    finished_at_ = QDateTime::currentDateTimeUtc();
    const auto& s = result_->summary();
    summary_ = summaryMap(s);
    summary_.insert(QStringLiteral("elapsedMs"), elapsedMs);
    categories_.clear();
    for (std::size_t i = 0; i < storage::kCategoryCount; ++i) {
        const auto category = static_cast<storage::Category>(i);
        auto row = totalsMap(s.categories[i]);
        row.insert({{"key", fromUtf8(storage::category_name(category))}, {"label", fromUtf8(storage::category_label(category))},
                    {"share", share(s.categories[i].logical_bytes, s.total.logical_bytes)}});
        categories_.append(row);
    }
    std::stable_sort(categories_.begin(), categories_.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("logical").toULongLong() > b.toMap().value("logical").toULongLong();
    });
    buckets_.clear();
    for (std::size_t i = 0; i < storage::kBucketCount; ++i) {
        auto row = totalsMap(s.buckets[i]);
        row.insert({{"index", static_cast<int>(i)}, {"label", fromUtf8(storage::bucket_label(static_cast<storage::Bucket>(i)))},
                    {"share", share(s.buckets[i].logical_bytes, s.total.logical_bytes)}});
        buckets_.append(row);
    }
    largest_folders_.clear();
    for (const auto index : result_->largest_folders(kLargestFolderRows)) largest_folders_.append(folderRow(index));
    small_file_folders_.clear();
    for (const auto index : result_->most_small_files(kSmallFileFolderRows)) small_file_folders_.append(folderRow(index));
    empty_folders_.clear();
    for (const auto index : result_->empty_folders(kEmptyFolderRows)) empty_folders_.append(folderRow(index));
    skipped_.clear();
    for (const auto& skipped : result_->protected_skipped()) {
        if (skipped_.size() >= kProblemRows) break;
        skipped_.append(QVariantMap{{"path", fromUtf8(skipped.path)}, {"reason", fromUtf8(skipped.reason)}, {"bytes", bytes(skipped.bytes)}});
    }
    problems_.clear();
    for (const auto& problem : result_->problems()) {
        if (problems_.size() >= kProblemRows) break;
        problems_.append(QVariantMap{{"path", fromUtf8(problem.path)}, {"reason", fromUtf8(problem.reason)}});
    }
    current_folder_ = result_->root();
    picks_.clear();
    ++pick_revision_;
    emit picksChanged();
    const auto seconds = QString::number(static_cast<double>(elapsedMs) / 1000.0, 'f', 1);
    if (s.cancelled) status_ = tr("Stopped after %1 s. Totals cover only what was measured.").arg(seconds);
    else if (s.unreadable_folders) status_ = tr("Finished in %1 s. Folders that could not be read: %2, so totals are incomplete.").arg(seconds).arg(s.unreadable_folders);
    else status_ = tr("Finished in %1 s.").arg(seconds);
    emit resultChanged();
    rebuildFiles();
    rebuildFolders();
    emit changed();
    // Notification text carries counts only, never paths.
    emit finished(s.complete(), tr("%1 files in %2 folders measured.").arg(s.total.files).arg(s.folders));
}

QString StorageController::fileGroupLabel() const {
    if (file_group_.startsWith(QStringLiteral("category:"))) {
        const auto key = file_group_.mid(9);
        for (std::size_t i = 0; i < storage::kCategoryCount; ++i)
            if (fromUtf8(storage::category_name(static_cast<storage::Category>(i))) == key)
                return fromUtf8(storage::category_label(static_cast<storage::Category>(i)));
    }
    if (file_group_.startsWith(QStringLiteral("bucket:"))) {
        const auto index = file_group_.mid(7).toInt();
        if (index >= 0 && index < static_cast<int>(storage::kBucketCount))
            return fromUtf8(storage::bucket_label(static_cast<storage::Bucket>(index)));
    }
    return tr("All types");
}

void StorageController::setFileGroup(const QString& group) {
    if (group == file_group_) return;
    file_group_ = group;
    rebuildFiles();
}

void StorageController::setOlderThanDays(int days) {
    days = std::max(0, days);
    if (days == older_than_days_) return;
    older_than_days_ = days;
    rebuildFiles();
}

void StorageController::setSortBy(const QString& sort) {
    static const QStringList kSorts{QStringLiteral("size"), QStringLiteral("oldest"), QStringLiteral("newest"), QStringLiteral("name")};
    const auto value = kSorts.contains(sort) ? sort : QStringLiteral("size");
    if (value == sort_by_) return;
    sort_by_ = value;
    rebuildFiles();
}

void StorageController::setMinimumBytes(qulonglong bytes) {
    if (bytes == minimum_bytes_) return;
    minimum_bytes_ = bytes;
    rebuildFiles();
}

void StorageController::setQuery(const QString& query) {
    if (query == query_) return;
    query_ = query;
    rebuildFiles();
}

void StorageController::rebuildFiles() {
    files_.clear();
    if (result_) {
        std::vector<storage::FileEntry> rows;
        if (file_group_.startsWith(QStringLiteral("category:"))) {
            const auto key = file_group_.mid(9).toStdString();
            for (std::size_t i = 0; i < storage::kCategoryCount; ++i)
                if (storage::category_name(static_cast<storage::Category>(i)) == key)
                    rows = result_->largest_in(static_cast<storage::Category>(i));
        } else if (file_group_.startsWith(QStringLiteral("bucket:"))) {
            const auto index = file_group_.mid(7).toInt();
            if (index >= 0 && index < static_cast<int>(storage::kBucketCount)) rows = result_->largest_in(static_cast<storage::Bucket>(index));
        } else {
            rows = result_->largest_files();
        }
        rows.erase(std::remove_if(rows.begin(), rows.end(), [this](const storage::FileEntry& e) { return e.logical_bytes < minimum_bytes_; }),
                   rows.end());
        // The lists are the largest files of each group; other orders re-sort that same set.
        if (sort_by_ == QStringLiteral("oldest") || sort_by_ == QStringLiteral("newest")) {
            const bool oldest = sort_by_ == QStringLiteral("oldest");
            std::stable_sort(rows.begin(), rows.end(), [oldest](const storage::FileEntry& a, const storage::FileEntry& b) {
                return oldest ? a.modified_unix < b.modified_unix : a.modified_unix > b.modified_unix;
            });
        } else if (sort_by_ == QStringLiteral("name")) {
            std::stable_sort(rows.begin(), rows.end(), [](const storage::FileEntry& a, const storage::FileEntry& b) {
                const auto an = QFileInfo(QDir::fromNativeSeparators(fromUtf8(a.path))).fileName();
                const auto bn = QFileInfo(QDir::fromNativeSeparators(fromUtf8(b.path))).fileName();
                return an.compare(bn, Qt::CaseInsensitive) < 0;
            });
        }
        const auto cutoff = older_than_days_ > 0
            ? QDateTime::currentSecsSinceEpoch() - static_cast<qint64>(older_than_days_) * kSecondsPerDay : 0;
        const auto total = result_->summary().total.logical_bytes;
        const auto protectedRoots = defaultProtectedRoots();
        listed_.clear();
        blocked_.clear();
        for (const auto& entry : rows) {
            if (cutoff && entry.modified_unix >= cutoff) continue;
            const auto path = fromUtf8(entry.path);
            if (!query_.isEmpty() && !path.contains(query_, Qt::CaseInsensitive)) continue;
            const auto modified = entry.modified_unix ? QDateTime::fromSecsSinceEpoch(entry.modified_unix).toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
            files_.append(QVariantMap{{"path", path}, {"name", QFileInfo(QDir::fromNativeSeparators(path)).fileName()},
                {"logical", bytes(entry.logical_bytes)}, {"onDisk", bytes(entry.on_disk_bytes)}, {"modified", modified},
                {"category", fromUtf8(storage::category_label(entry.category))}, {"placeholder", entry.placeholder},
                {"systemFile", entry.category == storage::Category::system}, {"share", share(entry.logical_bytes, total)},
                {"pickBlocked", blockReason(path, entry, protectedRoots)}});
            listed_.insert(path, Pick{path, entry.logical_bytes, entry.modified_unix});
            if (const auto reason = blockReason(path, entry, protectedRoots); !reason.isEmpty()) blocked_.insert(path, reason);
        }
    }
    emit filesChanged();
}

QVariantMap StorageController::folderRow(std::uint32_t index) const {
    const auto& folder = result_->folder(index);
    const auto total = result_->summary().total.logical_bytes;
    return {{"index", static_cast<int>(index)}, {"name", fromUtf8(folder.name)}, {"path", fromUtf8(result_->path_of(index))},
            {"logical", bytes(folder.total.logical_bytes)}, {"onDisk", bytes(folder.total.on_disk_bytes)},
            {"files", bytes(folder.total.files)}, {"smallFiles", bytes(folder.direct_small_files)},
            {"share", share(folder.total.logical_bytes, total)}};
}

void StorageController::rebuildFolders() {
    folders_.clear();
    breadcrumb_.clear();
    if (result_) {
        for (const auto index : result_->children(current_folder_)) folders_.append(folderRow(index));
        for (auto at = current_folder_; at != storage::kNoFolder; at = result_->folder(at).parent)
            breadcrumb_.prepend(QVariantMap{{"index", static_cast<int>(at)}, {"name", fromUtf8(result_->folder(at).name)}});
    }
    emit foldersChanged();
}

void StorageController::openFolder(int index) {
    if (!result_ || index < 0 || static_cast<std::size_t>(index) >= result_->folder_count()) return;
    current_folder_ = static_cast<std::uint32_t>(index);
    rebuildFolders();
}

void StorageController::openParent() {
    if (!result_ || current_folder_ == result_->root()) return;
    current_folder_ = result_->folder(current_folder_).parent;
    rebuildFolders();
}

bool StorageController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This item is no longer available.");
    emit changed();
    return false;
}

qulonglong StorageController::pickedBytes() const {
    qulonglong total = 0;
    for (const auto& pick : picks_) total += pick.bytes;
    return total;
}

QString StorageController::setPicked(const QString& path, bool picked) {
    if (!picked) {
        if (picks_.remove(path)) { ++pick_revision_; emit picksChanged(); }
        return {};
    }
    if (!listed_.contains(path)) return tr("That file is no longer listed.");
    if (const auto reason = blocked_.value(path); !reason.isEmpty()) return tr("This file can't be picked: %1.").arg(reason);
    picks_.insert(path, listed_.value(path));
    ++pick_revision_;
    emit picksChanged();
    return {};
}

void StorageController::clearPicks() {
    if (picks_.isEmpty()) return;
    picks_.clear();
    ++pick_revision_;
    emit picksChanged();
}

} // namespace zeroday
