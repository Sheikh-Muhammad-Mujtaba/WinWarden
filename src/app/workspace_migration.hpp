#pragma once
#include <QString>

class QSettings;

namespace zeroday {

// v0.3.0 renamed the product from ZeroDay Scanner to WinWarden, which moves the per-user
// workspace (%LOCALAPPDATA%\ZeroDayScanner\ZeroDayScanner -> %LOCALAPPDATA%\WinWarden\WinWarden)
// and the settings key. History, logs, registry backups and the quarantine vault live in the
// workspace, so the move must never lose or split it.

inline constexpr auto kLegacyOrganization = "ZeroDayScanner";
inline constexpr auto kLegacyApplication = "ZeroDayScanner";

struct WorkspaceChoice {
    QString path;     // the folder to use this run
    bool moved = false;
    QString note;     // empty, or why the old folder is still in use
};

// Uses `current` when it already exists or there is no `legacy` folder. Otherwise renames
// `legacy` to `current` in one step (same volume). If that fails (a file is open, access is
// denied), nothing is copied or deleted and `legacy` stays in use, so data is never split.
WorkspaceChoice resolveWorkspace(const QString& legacy, const QString& current);

// Copies every value from `legacy` into `current` when `current` holds none, then clears
// `legacy`. Returns the number of values copied.
int migrateSettings(QSettings& legacy, QSettings& current);

} // namespace zeroday
