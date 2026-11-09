#include "platform/explorer.hpp"
#include "platform/local_paths.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcess>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {

bool revealInFileManager(const QString& path) {
    const QFileInfo info(QDir::fromNativeSeparators(path));
    if (path.isEmpty() || path.contains(u'"') || !info.isAbsolute() || !info.exists() ||
        !localPathProblem(info.absolutePath()).isEmpty())
        return false;
#ifdef Q_OS_WIN
    wchar_t windows[MAX_PATH]{};
    const auto length = GetSystemWindowsDirectoryW(windows, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return false;
    QProcess explorer;
    explorer.setProgram(QDir::fromNativeSeparators(QString::fromWCharArray(windows, length)) + QStringLiteral("/explorer.exe"));
    explorer.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(info.absoluteFilePath())));
    return explorer.startDetached();
#else
    return QProcess::startDetached(QStringLiteral("xdg-open"), {info.absolutePath()});
#endif
}

} // namespace zeroday
