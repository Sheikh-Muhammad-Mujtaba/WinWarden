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

// Production resolver: GetSystemDirectory() + the allow-listed file name + the fixed arguments
// (checks and repairs; both are re-validated by maintenance::arguments_are_plain).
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
    bool abandoned = false;    // repairs only: the app was closing, so the runner stopped watching (the tool kept running)
    bool stop_refused = false; // a stop was requested but the tool had already started working (repairs)
};

constexpr std::chrono::hours kMaxRunTime{6};
constexpr std::uint64_t kMaxOutputBytes = 32ULL * 1024 * 1024;

// How a run may be ended (M23). Read-only checks use the defaults: Stop, the time limit and the
// output limit end the whole process tree (kill-on-close job). Repairs are not killable: no time
// limit, the output limit only stops recording, the process is not in a kill-on-close job, and a
// stop request is honoured only while `may_stop` returns true (chkdsk before it starts working).
struct RunOptions {
    bool killable = true;
    std::chrono::milliseconds limit = kMaxRunTime;  // killable runs only
    std::string input;                              // bytes written to stdin, then stdin is closed
    std::function<bool()> may_stop;                 // non-killable runs: is a stop safe right now?
    const std::atomic<bool>* abandon = nullptr;     // non-killable runs: stop watching, leave the tool running
};

// Starts the process with output piped (no console window, stdin closed, only the pipe ends
// inherited), streams decoded lines to `sinks`, and returns when it exits, is cancelled
// (the process tree is terminated), or hits the time or output limit. Blocking; call it off the UI thread.
ProcessRun runProcess(const LaunchSpec& spec, const std::atomic<bool>& cancel, const ProcessSinks& sinks,
                      std::chrono::milliseconds limit = kMaxRunTime);
ProcessRun runProcess(const LaunchSpec& spec, const std::atomic<bool>& cancel, const ProcessSinks& sinks, const RunOptions& options);
// The drive letter (upper case) of the running Windows, e.g. "C"; empty if unknown.
QString systemDriveLetter();
// Empty when `path` is an existing file (wim/esd) or a folder containing WinSxS (folder) on a local
// drive (fixed, removable or optical; never network), with no reparse point on the way.
QString repairSourceProblem(const QString& kind, const QString& path);

// Lower-case names of DISM/sfc/chkdsk processes that are already running (empty when none or unknown).
QStringList runningMaintenanceTools();
// Local fixed volumes (not network, removable, optical or RAM disks), as upper-case letters.
QStringList fixedLocalDrives();
bool isFixedLocalDrive(const QString& letter);
// %SystemRoot%\Logs\CBS\CBS.log and %SystemRoot%\Logs\DISM\dism.log (display only; never opened here).
QString windowsComponentLogPath();
QString windowsDismLogPath();

} // namespace zeroday
