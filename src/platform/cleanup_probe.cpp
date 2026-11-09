#include "platform/cleanup_probe.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#endif

namespace zeroday {

#ifdef Q_OS_WIN
QStringList runningProcessNames() {
    QStringList names;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return names;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        names.append(QString::fromWCharArray(entry.szExeFile));
    CloseHandle(snapshot);
    names.removeDuplicates();
    return names;
}

std::optional<RecycleBinInfo> queryRecycleBin() {
    SHQUERYRBINFO info{};
    info.cbSize = sizeof(info);
    if (FAILED(SHQueryRecycleBinW(nullptr, &info))) return std::nullopt;
    return RecycleBinInfo{static_cast<quint64>(info.i64Size), static_cast<quint64>(info.i64NumItems)};
}
#else
QStringList runningProcessNames() {
    QStringList names;
    for (const auto& pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool numeric = false;
        pid.toInt(&numeric);
        if (!numeric) continue;
        const auto target = QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget();
        if (!target.isEmpty()) names.append(QFileInfo(target).fileName());
    }
    names.removeDuplicates();
    return names;
}

std::optional<RecycleBinInfo> queryRecycleBin() { return std::nullopt; }
#endif

QHash<QString, QString> cleanupVariables(const QString& appDataFolder) {
    const auto environment = QProcessEnvironment::systemEnvironment();
    QHash<QString, QString> variables;
    for (const auto* name : {"LOCALAPPDATA", "APPDATA", "USERPROFILE", "TEMP", "WINDIR", "PROGRAMDATA"}) {
        const auto key = QString::fromLatin1(name);
        const auto value = environment.value(key);
        if (!value.isEmpty()) variables.insert(key, QDir::cleanPath(QDir::fromNativeSeparators(value)));
    }
    if (!appDataFolder.isEmpty()) variables.insert(QStringLiteral("ZERODAY_DATA"), QDir::cleanPath(appDataFolder));
    return variables;
}

} // namespace zeroday
