#include "app/workspace_migration.hpp"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QSettings>

namespace zeroday {

WorkspaceChoice resolveWorkspace(const QString& legacy, const QString& current) {
    WorkspaceChoice choice{current, false, {}};
    if (QFileInfo(current).isDir() || legacy.isEmpty() || !QFileInfo(legacy).isDir()) return choice;
    QDir().mkpath(QFileInfo(current).absolutePath());
    if (QDir().rename(legacy, current)) {
        choice.moved = true;
        // Remove the old parent folder only when the move left it empty.
        QDir().rmdir(QFileInfo(legacy).absolutePath());
        return choice;
    }
    choice.path = legacy;
    choice.note = QObject::tr("The workspace could not be moved to the WinWarden folder, so %1 is still used. "
                              "Close any program using it and restart WinWarden to move it.")
                      .arg(QDir::toNativeSeparators(legacy));
    return choice;
}

int migrateSettings(QSettings& legacy, QSettings& current) {
    if (!current.allKeys().isEmpty()) return 0;
    const auto keys = legacy.allKeys();
    for (const auto& key : keys) current.setValue(key, legacy.value(key));
    current.sync();
    if (current.status() != QSettings::NoError) return 0;
    legacy.clear();
    legacy.sync();
    return static_cast<int>(keys.size());
}

} // namespace zeroday
