#pragma once
#include "core/leftovers.hpp"
#include "platform/leftover_sources.hpp"
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <vector>

// Uninstalled-app leftovers scan (PLAN.md §16). Read-only: reads the Uninstall,
// vendor and Run registry keys and service entries, lists candidate folders by
// name and measures them from directory metadata. Nothing is opened, followed
// through a link, written or deleted.
namespace zeroday {

struct LeftoverRoot {
    QString location;  // label such as "ProgramData"
    QString path;      // folder whose direct children are candidates
};

// Everything the scan reads from the system, so tests can inject fixtures.
struct LeftoverEnvironment {
    std::function<std::vector<leftovers::InstalledApp>()> installedApps;
    std::function<std::vector<RegistryKeyInfo>()> vendorKeys;
    std::function<std::vector<RunEntryInfo>()> runEntries;
    std::function<QStringList()> serviceTargets;
    std::function<QStringList()> processPaths;
    std::function<QStringList()> pathDirectories;   // folders on the PATH: in use
    std::vector<LeftoverRoot> folderRoots;
    std::function<bool(const QString&)> pathExists;  // existence of a file or folder; metadata only
    QStringList knownUninstalled;                    // names this app saw installed earlier, now gone (installed_apps_seen)
    int maxItems = 5000;
    qint64 nowSecs = 0;
};
// The real sources of this PC.
LeftoverEnvironment systemLeftoverEnvironment();

// Records `apps` in the app database (installed_apps_seen: display names, publishers, dates;
// no paths) and returns the names seen installed earlier that are no longer installed.
// `nowUtc` is an ISO-8601 time. Returns an empty list when `database` is empty or unavailable.
struct AppHistory {
    QStringList gone;     // display names seen earlier, no longer installed
    int recorded = 0;     // distinct names recorded so far
    QString firstSeen;    // earliest first_seen_utc, or empty
    QString error;
};
AppHistory updateInstalledAppHistory(const QString& database, const std::vector<leftovers::InstalledApp>& apps, const QString& nowUtc);
// Deletes the installed-app history. Returns an error or empty.
QString clearInstalledAppHistory(const QString& database);

struct LeftoverItem {
    leftovers::Kind kind = leftovers::Kind::folder;
    leftovers::Confidence confidence = leftovers::Confidence::low;
    leftovers::Verdict verdict = leftovers::Verdict::listed;
    QString location, name, path;  // path: folder path or registry path
    QString matched;               // installed or earlier app the name matched
    QStringList reasons;
    quint64 files = 0, bytes = 0, onDisk = 0;
    qint64 modifiedMs = 0;
    bool partial = false;          // unreadable folders inside: size is a lower bound
    bool needsBackup = false;      // registry item: removal will need a verified backup (M19)
};

struct LeftoverScanResult {
    QList<LeftoverItem> items;
    quint64 installedApps = 0, orphanEntries = 0;
    quint64 excludedSystem = 0, excludedInstalled = 0, excludedReferenced = 0;
    quint64 foldersExamined = 0, keysExamined = 0, runEntriesExamined = 0;
    quint64 unreadableFolders = 0, linksSkipped = 0, notListed = 0;
    QStringList gaps;  // what was not checked, shown as coverage gaps
    bool cancelled = false;
    qint64 nowSecs = 0, elapsedMs = 0;
};

LeftoverScanResult runLeftoverScan(const LeftoverEnvironment& environment, const std::atomic_bool& cancel,
                                   const std::function<void(const QString&)>& progress = {});

// Batch removal (M19): the same rules applied again right before an item is removed,
// against a fresh inventory (installed apps, services, Run entries, processes).
struct LeftoverRecheck {
    leftovers::Inventory inventory;
    std::function<bool(const QString&)> pathExists;
    std::vector<LeftoverRoot> roots;
};
LeftoverRecheck prepareLeftoverRecheck(const LeftoverEnvironment& environment);
// Empty when the item would still be listed and selectable; otherwise why it is not.
QString leftoverRecheckProblem(const LeftoverRecheck& recheck, leftovers::Kind kind, const QString& name, const QString& path);

} // namespace zeroday