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
    bool system;
};

bool isDownloads(const QString& name) { return name.compare(QStringLiteral("Downloads"), Qt::CaseInsensitive) == 0; }

} // namespace

void walkStorage(const QString& root, storage::Analyzer& analyzer, const std::atomic_bool& cancel,
                 const StorageProgress& progress) {
    QElapsedTimer clock;
    clock.start();
    std::vector<Pending> stack{{analyzer.root(), QDir::cleanPath(root), false, false}};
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
        std::string reason;
        const auto listed = listDirectory(current.path, items, useIds, &reason);
        if (listed == ListResult::unreadable) { analyzer.add_unreadable(current.folder, reason + ": not counted"); continue; }
        if (listed == ListResult::partial) analyzer.add_unreadable(current.folder, reason + ": partly counted");
        for (const auto& item : items) {
            if (item.directory) {
                // Cloud folders are followed only when listing them downloads nothing.
                if (item.link || (item.cloud && item.recallOnOpen)) { analyzer.add_skipped_link(); continue; }
                const auto child = analyzer.add_folder(current.folder, item.name.toStdString());
                const bool system = current.system || (current.folder == analyzer.root() &&
                    item.name.compare(QStringLiteral("Windows"), Qt::CaseInsensitive) == 0);
                stack.push_back({child, joinPath(current.path, item.name), current.in_downloads || isDownloads(item.name), system});
                continue;
            }
            if (item.link) { analyzer.add_skipped_link(); continue; }
            const bool placeholder = item.cloud || item.offline || item.recallOnOpen;
            auto onDisk = item.allocation;
            if (!placeholder && item.compressedOrSparse) onDisk = compressedSize(joinPath(current.path, item.name), onDisk);
            const auto name = item.name.toStdString();
            analyzer.add_file(current.folder, name, item.size, onDisk, item.modifiedMs / kMsPerSecond,
                              storage::categorize(name, current.in_downloads, current.system), item.fileId, placeholder);
        }
    }
#ifdef Q_OS_WIN
    SetThreadErrorMode(oldMode, nullptr);
#endif
    analyzer.finish();
    if (progress) progress(analyzer.summary(), {});
}

} // namespace zeroday
