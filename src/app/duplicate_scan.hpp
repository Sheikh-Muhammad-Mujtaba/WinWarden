#pragma once
#include "core/protected_locations.hpp"
#include "core/duplicates.hpp"
#include <QList>
#include <QString>
#include <QStringList>
#include <array>
#include <atomic>
#include <functional>

namespace zeroday {

struct DuplicateScanOptions {
    QStringList roots;           // folders or drive roots, already validated as local
    dupes::Exclusions rules;
    protect::Exclusions protectedLocations;  // never entered, whatever `rules` say
    // Folders never skipped as a "code project" even when they hold a project file
    // (the user profile and the Users folder; drive roots are never projects either).
    QStringList neverProjectFolders;
    QString database;            // hash cache and open findings; empty = none
    bool reuseHashes = true;
    unsigned maxWorkers = 0;     // 0 = automatic (resource plan)
};

struct DuplicateCopyInfo {
    QString path;  // native separators
    qint64 modifiedMs = 0;
    qint64 createdMs = 0;
    bool protectedLocation = false;
    bool disposable = false;
    int hardLinkNames = 0;  // other names of this same file (not extra copies)
};

struct DuplicateGroupInfo {
    QString sha256;
    quint64 size = 0;
    bool openFinding = false;
    QList<DuplicateCopyInfo> copies;
};

struct DuplicateScanResult {
    QList<DuplicateGroupInfo> groups;
    std::array<quint64, dupes::kReasonCount> excluded{};  // files (file rules) or folders (folder rules)
    quint64 filesListed = 0, candidates = 0, quickChecked = 0, hashed = 0, reused = 0;
    quint64 hardLinkNames = 0, placeholders = 0, linksSkipped = 0, unreadableFolders = 0;
    quint64 hashFailed = 0, changed = 0;
    QStringList problems;  // bounded list of "path — reason"
    bool cancelled = false;
    qint64 elapsedMs = 0;
    unsigned workers = 1;
};

// Phases: "Listing", "Quick check", "Full check".
using DuplicateProgress = std::function<void(const QString& phase, quint64 done, quint64 total)>;

// Read-only: lists metadata, compares sizes, then hashes the ends of same-size
// files and finally the whole file. Runs on the caller's thread with its own
// bounded pool of readers. Never opens cloud placeholders or follows links.
DuplicateScanResult runDuplicateScan(const DuplicateScanOptions& options, const std::atomic_bool& cancel,
                                     const DuplicateProgress& progress = {});

} // namespace zeroday
