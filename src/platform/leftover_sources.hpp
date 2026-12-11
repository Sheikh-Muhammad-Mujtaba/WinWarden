#pragma once
#include "core/leftovers.hpp"
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <vector>

// Read-only system readers for the uninstalled-app leftovers scan (PLAN.md §16).
// Registry keys are only opened with KEY_READ; nothing is written, created or
// deleted, and no file is opened.
namespace zeroday {

struct RegistryKeyInfo {
    QString location;  // e.g. "HKCU\SOFTWARE", "HKLM\SOFTWARE (64-bit view)"
    QString name;      // key name under the location
    qint64 lastWriteMs = 0;
};

struct RunEntryInfo {
    QString location;  // e.g. "HKCU Run"
    QString name, command;
};

// Uninstall keys: HKLM 64-bit view, HKLM 32-bit view and HKCU.
std::vector<leftovers::InstalledApp> readUninstallEntries();
// Subkeys of HKCU\Software and HKLM\SOFTWARE in both views.
std::vector<RegistryKeyInfo> readVendorKeys();
// Run and RunOnce values of HKCU and HKLM (both views).
std::vector<RunEntryInfo> readRunEntries();
// Executables of services (ImagePath under HKLM\SYSTEM\CurrentControlSet\Services).
QStringList readServiceTargets();
// Full image paths of running processes (limited-rights query; protected ones are skipped).
QStringList runningProcessPaths();
// Microsoft Store / MSIX packages registered for the current user (HKCU AppModel repository),
// as InstalledApp entries (leftovers::store_package_apps). These apps are not in the Uninstall keys.
std::vector<leftovers::InstalledApp> readStorePackages();
// Programs installed without a Windows install record: every folder in `programsFolders`
// (for example %LOCALAPPDATA%\Programs, where per-user installers put apps), and every
// folder directly inside `searchRoots` (drive roots) that holds an uninstaller
// (leftovers::is_uninstaller_name). Each becomes an InstalledApp named after its folder.
std::vector<leftovers::InstalledApp> detectProgramFolders(const QStringList& programsFolders, const QStringList& searchRoots);
// detectProgramFolders for this PC: %LOCALAPPDATA%\Programs and the roots of fixed drives.
std::vector<leftovers::InstalledApp> readProgramFolders();
// Folders on this process's PATH (absolute, '/' separators, environment variables expanded).
QStringList pathDirectories();

// Full registry path of a vendor key, for display ("HKLM\SOFTWARE\WOW6432Node\Name").
QString registryDisplayPath(const RegistryKeyInfo& key);

} // namespace zeroday
