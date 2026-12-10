#include "platform/scan_exclusions.hpp"
#include "platform/leftover_sources.hpp"

#include <QDir>
#include <QStandardPaths>
#include <QString>
#include <string>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

namespace zeroday {
namespace {

std::string utf8(const QString& text) { return QDir::fromNativeSeparators(text).toStdString(); }

#ifdef Q_OS_WIN
QString knownFolder(const KNOWNFOLDERID& id) {
    PWSTR known = nullptr;
    QString path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &known))) path = QString::fromWCharArray(known);
    CoTaskMemFree(known);
    return path;
}
#endif

} // namespace

protect::Exclusions systemScanExclusions() {
    using protect::Reason;
    protect::Exclusions exclusions;
    std::vector<std::string> keep;
    const auto home = QDir::homePath();
    keep.push_back(utf8(home));
    for (const auto location : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation,
                                QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation})
        for (const auto& path : QStandardPaths::standardLocations(location)) keep.push_back(utf8(path));
#ifdef Q_OS_WIN
    wchar_t windows[MAX_PATH + 1]{};
    const auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (length && length < MAX_PATH) exclusions.add(utf8(QString::fromWCharArray(windows, static_cast<int>(length))), Reason::windows, keep);
    for (const auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramFilesX64, &FOLDERID_UserProgramFiles})
        if (const auto path = knownFolder(*id); !path.isEmpty()) exclusions.add(utf8(path), Reason::installed_program, keep);
    if (const auto path = knownFolder(FOLDERID_ProgramData); !path.isEmpty()) exclusions.add(utf8(path), Reason::system_data, keep);
    if (const auto local = knownFolder(FOLDERID_LocalAppData); !local.isEmpty())
        exclusions.add(utf8(local + QStringLiteral("/Microsoft/WindowsApps")), Reason::installed_program, keep);
    for (const auto& app : readUninstallEntries()) {
        auto location = QString::fromStdString(app.install_location).trimmed();
        if (location.size() >= 2 && location.startsWith(u'"') && location.endsWith(u'"')) location = location.mid(1, location.size() - 2);
        if (location.isEmpty()) continue;
        exclusions.add(utf8(QDir::cleanPath(QDir::fromNativeSeparators(location))), Reason::installed_program, keep);
    }
#endif
    return exclusions;
}

} // namespace zeroday
