#pragma once
#include "core/cleanup_policy.hpp"
#include "core/leftovers.hpp"
#include "core/removal_policy.hpp"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Batch removal service (PLAN.md §8 "Removal action", AGENTS.md "File actions").
// Runs on the caller's (worker) thread, one confirmed item at a time. Each item is
// journaled as pending before the batch, started immediately before it is touched
// and with its outcome right after. Every item is revalidated through handles just
// before acting; changed, linked, in-use, protected or out-of-root items are skipped
// and reported. Recycle Bin moves use IFileOperation and are refused, never turned
// into permanent deletion, when the shell cannot recycle an item.
namespace zeroday {

// One confirmed item exactly as the popup listed it. Built by the app from its own
// C++ models, never from QML text.
struct RemovalTarget {
    removal::Source source = removal::Source::storage_usage;
    removal::Target target = removal::Target::file;
    QString path;            // file or folder, or a registry key path ("HKCU\SOFTWARE\Vendor")
    QString root;            // confirmed root the item must stay in (folders: the folder itself)
    QString label;           // short source detail shown in the popup
    QString note;            // extra line shown in the popup
    quint64 bytes = 0;       // listed size (files: exact size checked again; folders: as measured)
    quint64 files = 0;
    qint64 modifiedMs = 0;   // files: last write when listed (compared to the second); 0 = not compared
    QString sha256;          // expected content (duplicates); empty = not hashed
    QString keptPath;        // duplicates: the kept copy, compared byte for byte before acting
    bool systemLocation = false;  // inside Windows/Program Files/ProgramData by a catalog or leftover root
    std::optional<cleanup::Rule> rule;  // folder_contents: which files of the folder are removed
    qint64 nowSecs = 0;                 // folder_contents: "now" for the rule's minimum age
    leftovers::Kind leftoverKind = leftovers::Kind::folder;
    QString leftoverName;
};

struct RemovalResult {
    removal::Outcome outcome = removal::Outcome::skipped;
    QString reason;
    quint64 bytes = 0, files = 0, links = 0, failedEntries = 0, keptEntries = 0;
    QString backupFile, backupSha256;
};

enum class RemovalFault { none, after_started, after_removed };

struct RemovalOptions {
    QString database;              // journal (required)
    QString backupFolder;          // registry backups
    QStringList protectedRoots;    // inside: refused unless the item is a catalog/leftover system location
    QStringList neverInside;       // never removed, never inside, never contained (database, vault, current log, app folder)
    QStringList neverContain;      // never removed or contained by a folder removal (profile, protected roots)
    std::vector<std::string> registryTestParents;  // tests only
    std::function<QString(const RemovalTarget&)> recheck;  // leftovers: empty when still eligible
    std::function<QStringList()> runningProcesses;         // cache rules: owning apps that must not run
    std::function<bool(const QString&)> hasRecycleBin;     // default: volumeHasRecycleBin
    RemovalFault fault = RemovalFault::none;
};

struct RemovalBatch {
    QString id;
    QList<RemovalResult> results;
    removal::Tally tally;
    bool cancelled = false;
    QString error;  // the batch could not run (journal unavailable)
};

using RemovalProgress = std::function<void(int index, int count, const QString& path)>;

// The real protected roots of this PC: Windows, Program Files (both) and ProgramData.
QStringList defaultProtectedRoots();
// Fixed local drives have a Recycle Bin; removable, network and unknown volumes are
// treated as having none (the shell's own refusal is a second gate).
bool volumeHasRecycleBin(const QString& path);
QString removalPathProblem(const RemovalTarget& item, const RemovalOptions& options);

RemovalBatch runRemovalBatch(const RemovalOptions& options, removal::Source source, removal::Mode mode,
                             const QList<RemovalTarget>& items, std::atomic_bool& cancel, const RemovalProgress& progress = {});
// After a crash: pending items become skipped, started ones interrupted, running batches
// interrupted. Nothing is repeated. Returns one row per recovered item.
QVariantList recoverRemovalJournal(const QString& database);
QVariantList removalJournal(const QString& database, int limit = 200);
// Removed (or interrupted) registry keys whose verified backup can be restored.
QVariantList registryBackups(const QString& database);
RemovalResult restoreRegistryAction(const RemovalOptions& options, const QString& actionId);

}  // namespace zeroday
