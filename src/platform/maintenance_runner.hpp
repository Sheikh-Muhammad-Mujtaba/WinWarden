#pragma once
#include "core/maintenance.hpp"

#include <QString>
#include <QStringList>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace zeroday {

// Windows system health tools, process side (PLAN.md section 14, M22). The runner only ever starts
// what a LaunchResolver returns for an allow-listed command; production uses systemLaunchSpec(),
// which maps the command to the absolute %SystemRoot%\System32 file. There is no shell, no PATH
// lookup and no free-text argument. Tests inject a resolver that points at a harmless helper program.
struct LaunchSpec {
    QString executable;     // absolute path
    QStringList arguments;  // fixed, validated by maintenance::arguments_are_plain
};

using LaunchResolver = std::function<std::optional<LaunchSpec>(const maintenance::ResolvedCommand&, QString* problem)>;

// Production resolver: GetSystemDirectory() + the allow-listed file name + the fixed arguments.
// Empty on non-Windows, if the file is missing, or if the arguments are not the allow-listed ones.
std::optional<LaunchSpec> systemLaunchSpec(const maintenance::ResolvedCommand& command, QString* problem);

struct ProcessSinks {
    std::function<void(const std::string& line)> line;                   // log lines (UTF-8), progress excluded
    std::function<void(int percent, const std::string& line)> progress;  // lines that carry a percentage
};

struct ProcessRun {
    bool started = false;
    QString start_error;
    std::uint32_t exit_code = 0;
    bool cancelled = false;
    bool timed_out = false;
    bool output_limit = false;
    bool utf16 = false;        // the tool wrote UTF-16 (sfc does)
    std::uint64_t bytes = 0;
};

constexpr std::chrono::hours kMaxRunTime{6};
constexpr std::uint64_t kMaxOutputBytes = 32ULL * 1024 * 1024;

// Starts the process with output piped (no console window, stdin closed, only the pipe ends
// inherited), streams decoded lines to `sinks`, and returns when it exits, is cancelled
// (the process tree is terminated), or hits the time or output limit. Blocking; call it off the UI thread.
ProcessRun runProcess(const LaunchSpec& spec, const std::atomic<bool>& cancel, const ProcessSinks& sinks,
                      std::chrono::milliseconds limit = kMaxRunTime);

// Lower-case names of DISM/sfc/chkdsk processes that are already running (empty when none or unknown).
QStringList runningMaintenanceTools();
// Local fixed volumes (not network, removable, optical or RAM disks), as upper-case letters.
QStringList fixedLocalDrives();
bool isFixedLocalDrive(const QString& letter);
// %SystemRoot%\Logs\CBS\CBS.log and %SystemRoot%\Logs\DISM\dism.log (display only; never opened here).
QString windowsComponentLogPath();
QString windowsDismLogPath();

} // namespace zeroday
