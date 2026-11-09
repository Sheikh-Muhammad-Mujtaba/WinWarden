#pragma once
#include <QHash>
#include <QString>
#include <QStringList>
#include <optional>

// Read-only probes used by the storage & cache scan (PLAN.md §9). None of them
// opens a file, changes the system or contacts the network.
namespace zeroday {

// Executable names of running processes (for example "Code.exe"), from a process
// snapshot. Empty when the snapshot fails.
QStringList runningProcessNames();

struct RecycleBinInfo {
    quint64 bytes = 0;
    quint64 items = 0;
};
// Total size and item count of the Recycle Bin on all drives (SHQueryRecycleBinW).
std::optional<RecycleBinInfo> queryRecycleBin();

// Values for the catalog path variables: LOCALAPPDATA, APPDATA, USERPROFILE, TEMP,
// WINDIR, PROGRAMDATA (environment) and ZERODAY_DATA (this app's data folder).
QHash<QString, QString> cleanupVariables(const QString& appDataFolder);

} // namespace zeroday
