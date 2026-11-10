#include "platform/maintenance_runner.hpp"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#endif

#include <algorithm>
#include <memory>
#include <thread>

namespace zeroday {

#ifdef Q_OS_WIN
namespace {

QString systemDirectory() {
    wchar_t buffer[MAX_PATH]{};
    const auto length = GetSystemDirectoryW(buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    return QString::fromWCharArray(buffer, static_cast<int>(length));
}

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE value) : h(value) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
    HANDLE release() { auto value = h; h = nullptr; return value; }
};

struct AttributeList {
    std::unique_ptr<char[]> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~AttributeList() { if (list) DeleteProcThreadAttributeList(list); }
};

// Output of the console tools is in the OEM code page unless they write UTF-8 or UTF-16.
std::string oemToUtf8(std::string_view text) {
    if (text.empty()) return {};
    const auto wide = MultiByteToWideChar(CP_OEMCP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (wide <= 0) return std::string(text);
    std::wstring buffer(static_cast<std::size_t>(wide), L'\0');
    MultiByteToWideChar(CP_OEMCP, 0, text.data(), static_cast<int>(text.size()), buffer.data(), wide);
    return QString::fromWCharArray(buffer.data(), wide).toUtf8().toStdString();
}

bool plainToken(const QString& text) {
    return std::all_of(text.begin(), text.end(), [](QChar c) { return c != u'"' && !c.isSpace() && c.unicode() >= 0x20; });
}

} // namespace

std::optional<LaunchSpec> systemLaunchSpec(const maintenance::ResolvedCommand& command, QString* problem) {
    const auto fail = [&](const QString& why) -> std::optional<LaunchSpec> {
        if (problem) *problem = why;
        return std::nullopt;
    };
    if (!maintenance::arguments_are_plain(command)) return fail(QStringLiteral("The command is not on the allow-list."));
    const auto directory = systemDirectory();
    if (directory.isEmpty()) return fail(QStringLiteral("The Windows system folder could not be found."));
    const auto path = QDir::toNativeSeparators(directory + QLatin1Char('\\') + QString::fromStdString(command.executable));
    if (!QFileInfo(path).isFile()) return fail(QStringLiteral("%1 was not found in the Windows system folder.").arg(QString::fromStdString(command.executable)));
    LaunchSpec spec{path, {}};
    for (const auto& argument : command.arguments) spec.arguments << QString::fromStdString(argument);
    return spec;
}

ProcessRun runProcess(const LaunchSpec& spec, const std::atomic<bool>& cancel, const ProcessSinks& sinks,
                      std::chrono::milliseconds limit) {
    ProcessRun run;
    const auto fail = [&](const QString& why) { run.start_error = why; return run; };
    if (spec.executable.isEmpty() || !QFileInfo(spec.executable).isAbsolute()) return fail(QStringLiteral("The program path must be absolute."));
    for (const auto& argument : spec.arguments)
        if (!plainToken(argument)) return fail(QStringLiteral("An argument contains characters that are not allowed."));
    if (spec.executable.contains(u'"')) return fail(QStringLiteral("The program path is not valid."));

    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle outRead, outWrite, inRead, inWrite;
    if (!CreatePipe(&outRead.h, &outWrite.h, &inheritable, 0)) return fail(QStringLiteral("Could not create the output pipe."));
    if (!CreatePipe(&inRead.h, &inWrite.h, &inheritable, 0)) return fail(QStringLiteral("Could not create the input pipe."));
    // The parent's ends must not be inherited.
    SetHandleInformation(outRead.h, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(inWrite.h, HANDLE_FLAG_INHERIT, 0);

    // Only the two child pipe ends may be inherited, even though other handles exist in this process.
    HANDLE inherited[2] = {inRead.h, outWrite.h};
    AttributeList attributes;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    attributes.storage = std::make_unique<char[]>(size);
    attributes.list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.storage.get());
    if (!InitializeProcThreadAttributeList(attributes.list, 1, 0, &size)) { attributes.list = nullptr; return fail(QStringLiteral("Could not prepare the process attributes.")); }
    if (!UpdateProcThreadAttribute(attributes.list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr))
        return fail(QStringLiteral("Could not restrict inherited handles."));

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inRead.h;
    startup.StartupInfo.hStdOutput = outWrite.h;
    startup.StartupInfo.hStdError = outWrite.h;
    startup.lpAttributeList = attributes.list;

    QString commandLine = QStringLiteral("\"") + QDir::toNativeSeparators(spec.executable) + QStringLiteral("\"");
    for (const auto& argument : spec.arguments) commandLine += QLatin1Char(' ') + argument;
    std::wstring mutableLine = commandLine.toStdWString();
    mutableLine.push_back(L'\0');
    const auto application = QDir::toNativeSeparators(spec.executable).toStdWString();
    const auto directory = systemDirectory().toStdWString();

    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (job.h) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }

    PROCESS_INFORMATION info{};
    // The application name is the absolute path, so PATH and the current folder are never searched.
    if (!CreateProcessW(application.c_str(), mutableLine.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                        directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &info))
        return fail(QStringLiteral("Windows could not start the program (error %1).").arg(GetLastError()));
    Handle process(info.hProcess), thread(info.hThread);
    const bool inJob = job.h && AssignProcessToJobObject(job.h, process.h);
    ResumeThread(thread.h);
    outWrite.reset();
    inRead.reset();
    inWrite.reset();  // the child sees end-of-input immediately
    run.started = true;

    maintenance::OutputDecoder decoder(oemToUtf8);
    const auto sink = [&](std::string&& text) {
        if (const auto percent = maintenance::parse_progress(text)) {
            if (sinks.progress) sinks.progress(*percent, text);
        } else if (sinks.line) {
            sinks.line(text);
        }
    };
    const auto stop = [&]() {
        if (inJob) TerminateJobObject(job.h, 1);
        else TerminateProcess(process.h, 1);
    };
    const auto started = std::chrono::steady_clock::now();
    std::vector<char> buffer(16 * 1024);
    const auto pump = [&]() {
        bool any = false;
        for (;;) {
            DWORD available = 0;
            if (!PeekNamedPipe(outRead.h, nullptr, 0, nullptr, &available, nullptr) || available == 0) break;
            DWORD got = 0;
            if (!ReadFile(outRead.h, buffer.data(), static_cast<DWORD>(std::min<std::size_t>(buffer.size(), available)), &got, nullptr) || got == 0) break;
            run.bytes += got;
            decoder.feed(std::string_view(buffer.data(), got), sink);
            any = true;
            if (run.bytes > kMaxOutputBytes) break;
        }
        return any;
    };
    for (;;) {
        const bool any = pump();
        if (run.bytes > kMaxOutputBytes) { run.output_limit = true; stop(); break; }
        if (cancel.load()) { run.cancelled = true; stop(); break; }
        if (std::chrono::steady_clock::now() - started > limit) { run.timed_out = true; stop(); break; }
        if (WaitForSingleObject(process.h, any ? 0 : 40) == WAIT_OBJECT_0) break;
    }
    WaitForSingleObject(process.h, 5000);
    if (!run.cancelled && !run.timed_out && !run.output_limit) pump();
    decoder.finish(sink);
    run.utf16 = decoder.utf16();
    DWORD code = 0;
    if (GetExitCodeProcess(process.h, &code)) run.exit_code = code;
    return run;
}

QStringList runningMaintenanceTools() {
    QStringList found;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.h == INVALID_HANDLE_VALUE) { snapshot.h = nullptr; return found; }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    static const QStringList watched{QStringLiteral("dism.exe"), QStringLiteral("dismhost.exe"), QStringLiteral("sfc.exe"), QStringLiteral("chkdsk.exe")};
    for (BOOL ok = Process32FirstW(snapshot.h, &entry); ok; ok = Process32NextW(snapshot.h, &entry)) {
        const auto name = QString::fromWCharArray(entry.szExeFile).toLower();
        if (watched.contains(name) && !found.contains(name)) found << name;
    }
    return found;
}

QStringList fixedLocalDrives() {
    QStringList drives;
    const auto mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        const wchar_t root[4] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if (GetDriveTypeW(root) == DRIVE_FIXED) drives << QString(QChar(u'A' + i));
    }
    return drives;
}

#else  // Windows is the only supported platform for these tools for now.

std::optional<LaunchSpec> systemLaunchSpec(const maintenance::ResolvedCommand&, QString* problem) {
    if (problem) *problem = QStringLiteral("Windows system health tools are only available on Windows.");
    return std::nullopt;
}
ProcessRun runProcess(const LaunchSpec&, const std::atomic<bool>&, const ProcessSinks&, std::chrono::milliseconds) {
    ProcessRun run;
    run.start_error = QStringLiteral("Windows system health tools are only available on Windows.");
    return run;
}
QStringList runningMaintenanceTools() { return {}; }
QStringList fixedLocalDrives() { return {}; }

#endif

bool isFixedLocalDrive(const QString& letter) {
    return letter.size() == 1 && fixedLocalDrives().contains(letter.toUpper());
}

QString windowsComponentLogPath() {
    const auto root = qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"));
    return QDir::toNativeSeparators(root + QStringLiteral("/Logs/CBS/CBS.log"));
}
QString windowsDismLogPath() {
    const auto root = qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"));
    return QDir::toNativeSeparators(root + QStringLiteral("/Logs/DISM/dism.log"));
}

} // namespace zeroday
