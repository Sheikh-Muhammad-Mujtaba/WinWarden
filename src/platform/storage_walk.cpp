#include "platform/storage_walk.hpp"
#include "platform/dir_listing.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

constexpr qint64 kProgressIntervalMs = 250;
constexpr std::int64_t kMsPerSecond = 1000;

struct Pending {
    std::uint32_t folder;
    QString path;
    bool in_downloads;
    bool cache;
};

bool isDriveRootPath(const QString& path) {
    const auto clean = QDir::fromNativeSeparators(path);
    return (clean.size() == 2 || (clean.size() == 3 && clean[2] == u'/')) && clean[1] == u':';
}

bool isDownloads(const QString& name) { return name.compare(QStringLiteral("Downloads"), Qt::CaseInsensitive) == 0; }

} // namespace

void walkStorage(const QString& root, storage::Analyzer& analyzer, const std::atomic_bool& cancel,
                 const StorageProgress& progress, const protect::Exclusions& exclusions) {
    QElapsedTimer clock;
    clock.start();
    const auto start = QDir::cleanPath(root);
    std::vector<Pending> stack{{analyzer.root(), start, false, protect::is_cache_folder_name(QDir(start).dirName().toStdString())}};
    const auto report = [&](const QString& folder) {
        if (progress && clock.elapsed() >= kProgressIntervalMs) { progress(analyzer.summary(), folder); clock.restart(); }
    };
    // NTFS file IDs are unique per volume, so hard links are counted once there.
    // FAT and exFAT have no stable IDs and ReFS needs 128-bit IDs: no de-duplication.
    const bool useIds = hasStableFileIds(root);
    std::vector<DirItem> items;
#ifdef Q_OS_WIN
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
#endif
    while (!stack.empty()) {
        if (cancel) { analyzer.set_cancelled(); break; }
        const auto current = std::move(stack.back());
        stack.pop_back();
        report(current.path);
        const bool atDriveRoot = isDriveRootPath(current.path);
        std::string reason;
        const auto listed = listDirectory(current.path, items, useIds, &reason);
        if (listed == ListResult::unreadable) { analyzer.add_unreadable(current.folder, reason + ": not counted"); continue; }
        if (listed == ListResult::partial) analyzer.add_unreadable(current.folder, reason + ": partly counted");
        for (const auto& item : items) {
            if (item.directory) {
                // Cloud folders are followed only when listing them downloads nothing.
                if (item.link || (item.cloud && item.recallOnOpen)) { analyzer.add_skipped_link(current.folder); continue; }
                const auto path = joinPath(current.path, item.name);
                const auto name = item.name.toStdString();
                if (const auto excluded = exclusions.folder_reason(QDir::fromNativeSeparators(path).toStdString())) {
                    analyzer.add_protected_folder(current.folder, name, protect::reason_label(*excluded));
                    continue;
                }
                const auto child = analyzer.add_folder(current.folder, name);
                stack.push_back({child, path, current.in_downloads || isDownloads(item.name),
                                 current.cache || protect::is_cache_folder_name(name)});
                continue;
            }
            if (item.link) { analyzer.add_skipped_link(current.folder); continue; }
            if (atDriveRoot && protect::drive_root_system_file(item.name.toStdString())) {
                const auto name = item.name.toStdString();
                analyzer.add_protected_file(current.folder, name, item.size, protect::drive_root_file_purpose(name));
                continue;
            }
            const bool placeholder = item.cloud || item.offline || item.recallOnOpen;
            auto onDisk = item.allocation;
            if (!placeholder && item.compressedOrSparse) onDisk = compressedSize(joinPath(current.path, item.name), onDisk);
            const auto name = item.name.toStdString();
            analyzer.add_file(current.folder, name, item.size, onDisk, item.modifiedMs / kMsPerSecond,
                              storage::categorize(name, current.in_downloads, false, current.cache), item.fileId, placeholder);
        }
    }
#ifdef Q_OS_WIN
    SetThreadErrorMode(oldMode, nullptr);
#endif
    analyzer.finish();
    if (progress) progress(analyzer.summary(), {});
}

} // namespace zeroday
