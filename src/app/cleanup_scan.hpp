#pragma once
#include "core/cleanup_policy.hpp"
#include "platform/cleanup_probe.hpp"
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <optional>

// Storage & cache scan (PLAN.md §9): loads the rule catalog and measures each
// rule's folders from directory metadata only. Nothing is opened, read beyond
// metadata, followed through a link or changed.
namespace zeroday {

struct CleanupCatalogLoad {
    cleanup::Catalog catalog;
    QStringList issues;  // empty when the catalog is valid
    [[nodiscard]] bool ok() const { return issues.isEmpty(); }
};

// Strict parse: unknown fields, wrong types and every core validation problem
// are reported. An invalid catalog must not be used.
CleanupCatalogLoad parseCleanupCatalog(const QByteArray& json);
// The catalog embedded as :/cleanup/rules.json.
CleanupCatalogLoad loadBuiltInCleanupCatalog();

// Everything the scan reads from the system, so tests can point it at fixtures.
struct CleanupEnvironment {
    QHash<QString, QString> variables;  // catalog variable -> folder ('/' separators)
    QStringList running;                // running executable names
    std::function<std::optional<RecycleBinInfo>()> recycleBin;
    QString currentLog;                 // the log file this app is writing; never selectable
    qint64 nowSecs = 0;
    bool elevated = false;
    int maxItemsPerView = 5000;
};
// The real environment of this PC (variables, process snapshot, Recycle Bin query).
CleanupEnvironment systemCleanupEnvironment(const QString& appDataFolder, bool elevated);

enum class CleanupRuleState { measured, partial, not_found, skipped_running, needs_admin, unreadable, guidance_only, unavailable, cancelled };
QString cleanupStateName(CleanupRuleState state);

struct CleanupRuleResult {
    cleanup::Rule rule;
    CleanupRuleState state = CleanupRuleState::not_found;
    QString reason;
    QStringList roots;          // folders that exist and were listed
    QStringList runningOwners;  // owning processes found running
    quint64 files = 0, bytes = 0, onDisk = 0;
    quint64 recentFiles = 0, recentBytes = 0;  // newer than min_age_days; not counted
    quint64 protectedFiles = 0, placeholders = 0, linksSkipped = 0, unreadableFolders = 0;
    qint64 oldestMs = 0, newestMs = 0;
};

struct CleanupItem {
    QString ruleId, app, group, path, folder;  // folder: parent folder relative to the rule root
    cleanup::Tier tier = cleanup::Tier::history;
    quint64 size = 0, onDisk = 0;
    qint64 modifiedMs = 0, createdMs = 0;
    bool currentLog = false;   // this app's log being written: never selectable
    bool appRunning = false;   // owning app is running: not selectable
};

struct CleanupScanResult {
    QList<CleanupRuleResult> rules;
    QList<CleanupItem> history, logs;
    quint64 historyTruncated = 0, logsTruncated = 0;
    bool cancelled = false;
    qint64 nowSecs = 0;
    qint64 elapsedMs = 0;
};

CleanupScanResult runCleanupScan(const cleanup::Catalog& catalog, const CleanupEnvironment& environment,
                                 const std::atomic_bool& cancel, const std::function<void(const QString&)>& progress = {});

} // namespace zeroday
