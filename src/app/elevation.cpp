#include "app/elevation.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <lmcons.h>
#endif

namespace zeroday {
namespace {
#ifdef Q_OS_WIN
// Quotes one argument for CreateProcess/ShellExecute command-line parsing.
QString quoteArgument(const QString& argument) {
    if (!argument.isEmpty() && !argument.contains(QRegularExpression(QStringLiteral("[\\s\"]")))) return argument;
    QString quoted = QStringLiteral("\"");
    int backslashes = 0;
    for (const QChar c : argument) {
        if (c == QLatin1Char('\\')) { ++backslashes; continue; }
        if (c == QLatin1Char('"')) quoted += QString(backslashes * 2 + 1, QLatin1Char('\\'));
        else quoted += QString(backslashes, QLatin1Char('\\'));
        backslashes = 0;
        quoted += c;
    }
    quoted += QString(backslashes * 2, QLatin1Char('\\'));
    return quoted + QLatin1Char('"');
}
#endif
} // namespace

bool isProcessElevated() {
#ifdef Q_OS_WIN
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
#else
    return false;
#endif
}

RelaunchResult relaunchElevated(const QStringList& arguments) {
#ifdef Q_OS_WIN
    wchar_t path[MAX_PATH * 4]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH * 4);
    if (!length || length >= MAX_PATH * 4) return RelaunchResult::failed;
    QStringList quoted;
    for (const auto& argument : arguments) quoted.append(quoteArgument(argument));
    const auto parameters = quoted.join(QLatin1Char(' ')).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = path;
    info.lpParameters = parameters.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) return RelaunchResult::started;
    return GetLastError() == ERROR_CANCELLED ? RelaunchResult::declined : RelaunchResult::failed;
#else
    Q_UNUSED(arguments);
    return RelaunchResult::failed;
#endif
}

void hardenDllSearch() {
#ifdef Q_OS_WIN
    // Application folder, System32 and explicitly added folders only; never the current directory.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    SetDllDirectoryW(L"");
#endif
}

QString currentAccount() {
#ifdef Q_OS_WIN
    wchar_t name[UNLEN + 1]{};
    DWORD size = UNLEN + 1;
    return GetUserNameW(name, &size) && size > 1 ? QString::fromWCharArray(name, static_cast<int>(size - 1)) : QString{};
#else
    return qEnvironmentVariable("USER");
#endif
}

bool runsFromProtectedFolder(const QString& executableDirectory) {
    const auto folder = QDir::cleanPath(executableDirectory) + QLatin1Char('/');
    for (const auto* variable : {"ProgramFiles", "ProgramFiles(x86)", "ProgramW6432"}) {
        const auto root = qEnvironmentVariable(variable);
        if (root.isEmpty()) continue;
        if (folder.startsWith(QDir::cleanPath(QDir::fromNativeSeparators(root)) + QLatin1Char('/'), Qt::CaseInsensitive))
            return true;
    }
    return false;
}

ElevationState::ElevationState(bool persist, QObject* parent)
    : QObject(parent), persist_(persist), elevated_(isProcessElevated()), account_(currentAccount()),
      protected_folder_(runsFromProtectedFolder(QCoreApplication::applicationDirPath())) {
    if (persist_) prompt_at_launch_ = QSettings().value(QString::fromLatin1(kPromptAtLaunchKey), true).toBool();
}

void ElevationState::setPromptAtLaunch(bool value) {
    if (prompt_at_launch_ == value) return;
    prompt_at_launch_ = value;
    if (persist_) QSettings().setValue(QString::fromLatin1(kPromptAtLaunchKey), value);
    emit promptAtLaunchChanged();
}

void ElevationState::restartElevated() {
    if (elevated_) return;
    switch (relaunchElevated({QStringLiteral("--elevated-relaunch")})) {
    case RelaunchResult::started:
        QCoreApplication::quit();
        return;
    case RelaunchResult::declined:
        status_ = tr("Administrator rights were not granted; still in limited mode.");
        break;
    case RelaunchResult::failed:
        status_ = tr("Windows could not start an administrator copy of the app.");
        break;
    }
    emit statusChanged();
}

} // namespace zeroday
