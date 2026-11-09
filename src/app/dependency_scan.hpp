#pragma once
#include "core/dependency_folders.hpp"
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <vector>

// Dependency-folder finder (PLAN.md §11): finds top-level node_modules (and,
// optionally, other regenerable folders) and measures them from directory
// metadata only. Nothing is opened, followed through a link or changed.
namespace zeroday {

struct DependencyScanOptions {
    QStringList roots;           // folders or drive roots, already validated as local
    bool includeExtras = false;  // .next, .nuxt, .turbo, .parcel-cache, __pycache__, .pytest_cache, .mypy_cache
    int maxFolders = 20000;      // listed rows; more are counted, not listed
};

struct DependencyFolderInfo {
    QString path;         // the dependency folder, native separators
    QString projectPath;  // its parent folder, native separators
    deps::Kind kind = deps::Kind::node_modules;
    deps::Manager manager = deps::Manager::unknown;
    deps::Location location = deps::Location::project;
    QStringList lockfiles;  // lockfile names found beside it
    bool manifest = false;  // package.json (or a Python manifest for Python caches)
    quint64 files = 0, bytes = 0, onDisk = 0;
    quint64 hardLinkNames = 0;  // extra names of a file already counted in this folder
    quint64 sharedFiles = 0;    // files hard-linked into another folder that was found
    quint64 linksSkipped = 0, unreadableFolders = 0, placeholders = 0;
    qint64 folderModifiedMs = 0, newestEntryMs = 0, manifestModifiedMs = 0, lockfileModifiedMs = 0, lastActivityMs = 0;
    bool partial = false;  // unreadable folders inside, or the scan stopped while measuring it
    std::vector<deps::Warning> warnings;
    bool selectable = true;
    bool needsExplicitTick = false;
};

struct DependencyScanResult {
    QList<DependencyFolderInfo> folders;
    quint64 notListed = 0;            // found beyond maxFolders
    quint64 foldersSearched = 0;      // folders listed while searching (outside dependency folders)
    quint64 unreadableFolders = 0;    // while searching
    quint64 linksSkipped = 0;         // while searching
    quint64 excludedFolders = 0;      // Windows, Recycle Bin, .git, ... never entered
    quint64 uniqueBytes = 0, uniqueOnDisk = 0;  // all listed folders, each hard-linked file counted once
    QStringList problems;             // bounded list of "path — reason"
    bool includeExtras = false;
    bool cancelled = false;
    qint64 nowSecs = 0;
    qint64 elapsedMs = 0;
};

using DependencyProgress = std::function<void(quint64 searched, quint64 found)>;

// Read-only search on the caller's thread. Discovery stops descending at the first
// dependency folder on each path; only that folder is reported and measured, so
// nested node_modules are part of it. Junctions and symbolic links (pnpm, yarn
// workspaces) are never followed; on NTFS each hard-linked file is counted once.
DependencyScanResult runDependencyScan(const DependencyScanOptions& options, const std::atomic_bool& cancel,
                                       const DependencyProgress& progress = {});

} // namespace zeroday
