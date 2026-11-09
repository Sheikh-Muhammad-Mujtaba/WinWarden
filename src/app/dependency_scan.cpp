#include "app/dependency_scan.hpp"
#include "platform/dir_listing.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

constexpr int kMaxProblems = 500;
constexpr qint64 kProgressIntervalMs = 200;
constexpr std::uint32_t kSharedFlag = 0x80000000U;
constexpr std::uint32_t kOwnerMask = 0x7FFFFFFFU;

struct Pending {
    QString path;
    bool driveRoot;
};

bool isDriveRoot(const QString& path) { return path.size() == 3 && path[1] == u':' && path[2] == u'/'; }

QString parentOf(const QString& path) {
    const auto parent = QFileInfo(path).absolutePath();
    return parent.size() == 2 && parent[1] == u':' ? parent + u'/' : parent;
}

deps::ProjectFiles projectFilesOf(const std::vector<DirItem>& items) {
    deps::ProjectFiles files;
    for (const auto& item : items)
        if (!item.link) deps::note_project_entry(files, item.name.toStdString(), item.directory, item.modifiedMs);
    return files;
}

class Scanner {
public:
    Scanner(const DependencyScanOptions& options, const std::atomic_bool& cancel, const DependencyProgress& progress,
            DependencyScanResult& result)
        : options_(options), cancel_(cancel), progress_(progress), result_(result) {
        throttle_.start();
    }

    void searchRoot(const QString& rootInput) {
        auto root = QDir::cleanPath(QDir::fromNativeSeparators(rootInput));
        if (root.size() == 2 && root[1] == u':') root += u'/';
        useIds_ = hasStableFileIds(root);
        serial_ = volumeSerial(root);
        // The chosen folder may itself be a dependency folder.
        if (!isDriveRoot(root)) {
            if (const auto kind = deps::match_folder(QFileInfo(root).fileName().toStdString(), options_.includeExtras)) {
                std::vector<DirItem> siblings;
                std::string reason;
                const auto parent = parentOf(root);
                std::int64_t modified = 0;
                if (listDirectory(parent, siblings, false, &reason) != ListResult::unreadable) {
                    const auto name = QFileInfo(root).fileName();
                    for (const auto& item : siblings)
                        if (item.name.compare(name, Qt::CaseInsensitive) == 0) modified = item.modifiedMs;
                }
                found(root, parent, *kind, projectFilesOf(siblings), modified);
                return;
            }
        }
        std::vector<Pending> stack{{root, isDriveRoot(root)}};
        std::vector<DirItem> items;
        while (!stack.empty()) {
            if (cancel_) { result_.cancelled = true; return; }
            const auto current = std::move(stack.back());
            stack.pop_back();
            ++result_.foldersSearched;
            report();
            std::string reason;
            const auto listed = listDirectory(current.path, items, false, &reason);
            if (listed == ListResult::unreadable) {
                ++result_.unreadableFolders;
                problem(current.path, QString::fromStdString(reason) + QStringLiteral(": not searched"));
                continue;
            }
            if (listed == ListResult::partial) {
                ++result_.unreadableFolders;
                problem(current.path, QString::fromStdString(reason) + QStringLiteral(": partly searched"));
            }
            std::optional<deps::ProjectFiles> project;  // read from this listing when a dependency folder is here
            for (const auto& item : items) {
                if (!item.directory) continue;
                // Junctions, symbolic links and cloud folders that would download a listing are not followed.
                if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
                if (const auto kind = deps::match_folder(item.name.toStdString(), options_.includeExtras)) {
                    if (!project) project = projectFilesOf(items);
                    // Discovery stops here: anything nested inside is part of this folder.
                    found(joinPath(current.path, item.name), current.path, *kind, *project, item.modifiedMs);
                    if (cancel_) { result_.cancelled = true; return; }
                    continue;
                }
                if (deps::skip_during_discovery(item.name.toStdString(), current.driveRoot)) { ++result_.excludedFolders; continue; }
                stack.push_back({joinPath(current.path, item.name), false});
            }
        }
    }

private:
    void report(bool force = false) {
        if (progress_ && (force || throttle_.elapsed() >= kProgressIntervalMs)) {
            progress_(result_.foldersSearched, found_);
            throttle_.restart();
        }
    }

    void problem(const QString& path, const QString& reason) {
        if (result_.problems.size() < kMaxProblems) result_.problems.append(QDir::toNativeSeparators(path) + QStringLiteral(" — ") + reason);
    }

    // Measures one dependency folder from metadata and adds its row.
    void found(const QString& path, const QString& project, deps::Kind kind, const deps::ProjectFiles& files, std::int64_t modifiedMs) {
        ++found_;
        // Beyond the row limit a folder is counted, not measured.
        if (result_.folders.size() >= options_.maxFolders) { ++result_.notListed; report(); return; }
        const auto index = static_cast<std::uint32_t>(result_.folders.size());
        DependencyFolderInfo info;
        info.path = QDir::toNativeSeparators(path);
        info.projectPath = QDir::toNativeSeparators(project);
        info.kind = kind;
        info.folderModifiedMs = modifiedMs;
        deps::InstallMarkers markers;
        auto& ids = ids_[serial_];
        std::unordered_set<std::uint64_t> local;
        std::vector<QString> stack{path};
        std::vector<DirItem> items;
        bool top = true;
        while (!stack.empty()) {
            if (cancel_) { info.partial = true; break; }
            const auto current = std::move(stack.back());
            stack.pop_back();
            std::string reason;
            const auto result = listDirectory(current, items, useIds_, &reason);
            if (result == ListResult::unreadable || result == ListResult::partial) {
                ++info.unreadableFolders;
                info.partial = true;
                problem(current, QString::fromStdString(reason) + (result == ListResult::unreadable ? QStringLiteral(": not counted")
                                                                                                  : QStringLiteral(": partly counted")));
                if (result == ListResult::unreadable) { top = false; continue; }
            }
            for (const auto& item : items) {
                if (top && kind == deps::Kind::node_modules) deps::note_install_entry(markers, item.name.toStdString(), item.directory);
                info.newestEntryMs = std::max<qint64>(info.newestEntryMs, item.modifiedMs);
                if (item.directory) {
                    if (item.link || (item.cloud && item.recallOnOpen)) { ++info.linksSkipped; continue; }
                    stack.push_back(joinPath(current, item.name));
                    continue;
                }
                // File symbolic links are names, not content: not followed, not counted.
                if (item.link) { ++info.linksSkipped; continue; }
                const bool placeholder = item.cloud || item.offline || item.recallOnOpen;
                auto onDisk = item.allocation;
                if (!placeholder && item.compressedOrSparse) onDisk = compressedSize(joinPath(current, item.name), onDisk);
                if (placeholder) ++info.placeholders;
                bool unique = true;
                if (item.fileId) {
                    // Another name of a file already counted in this folder.
                    if (!local.insert(item.fileId).second) { ++info.hardLinkNames; continue; }
                    const auto [it, inserted] = ids.emplace(item.fileId, index);
                    if (!inserted) {
                        // The same file was counted in another folder found earlier.
                        const auto owner = it->second & kOwnerMask;
                        unique = false;
                        ++info.sharedFiles;
                        if (!(it->second & kSharedFlag)) {
                            it->second |= kSharedFlag;
                            if (owner < static_cast<std::uint32_t>(result_.folders.size())) ++result_.folders[static_cast<qsizetype>(owner)].sharedFiles;
                        }
                    }
                }
                ++info.files;
                info.bytes += item.size;
                info.onDisk += onDisk;
                if (unique) { result_.uniqueBytes += item.size; result_.uniqueOnDisk += onDisk; }
            }
            top = false;
            report();
        }
        info.manager = deps::is_javascript(kind) ? deps::guess_manager(files, markers) : deps::Manager::unknown;
        info.location = deps::classify_location(info.path.toStdString());
        info.manifest = deps::is_javascript(kind) ? files.package_json : files.python_project;
        for (const auto lockfile : files.lockfiles) info.lockfiles << QString::fromUtf8(deps::lockfile_name(lockfile).data());
        info.manifestModifiedMs = files.manifest_modified_ms;
        info.lockfileModifiedMs = files.newest_lockfile_ms;
        info.lastActivityMs = deps::last_activity_ms({info.folderModifiedMs, info.newestEntryMs, info.manifestModifiedMs, info.lockfileModifiedMs});
        const auto assessment = deps::assess(kind, files, markers, info.location, info.partial);
        info.warnings = assessment.warnings;
        info.selectable = assessment.selectable;
        info.needsExplicitTick = assessment.needs_explicit_tick;
        result_.folders.append(std::move(info));
        report(true);
    }

    const DependencyScanOptions& options_;
    const std::atomic_bool& cancel_;
    const DependencyProgress& progress_;
    DependencyScanResult& result_;
    QElapsedTimer throttle_;
    quint64 found_ = 0;
    bool useIds_ = false;
    std::uint32_t serial_ = 0;
    // Per volume: NTFS file ID -> index of the first folder that counted it (+ shared flag).
    std::unordered_map<std::uint32_t, std::unordered_map<std::uint64_t, std::uint32_t>> ids_;
};

} // namespace

DependencyScanResult runDependencyScan(const DependencyScanOptions& options, const std::atomic_bool& cancel,
                                       const DependencyProgress& progress) {
    DependencyScanResult result;
    result.includeExtras = options.includeExtras;
    result.nowSecs = QDateTime::currentSecsSinceEpoch();
    QElapsedTimer clock;
    clock.start();
#ifdef Q_OS_WIN
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
#endif
    Scanner scanner(options, cancel, progress, result);
    for (const auto& root : options.roots) {
        if (cancel) { result.cancelled = true; break; }
        scanner.searchRoot(root);
    }
#ifdef Q_OS_WIN
    SetThreadErrorMode(oldMode, nullptr);
#endif
    std::stable_sort(result.folders.begin(), result.folders.end(),
                     [](const DependencyFolderInfo& a, const DependencyFolderInfo& b) { return a.bytes > b.bytes; });
    result.elapsedMs = clock.elapsed();
    return result;
}

} // namespace zeroday
