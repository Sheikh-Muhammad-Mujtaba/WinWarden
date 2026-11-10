#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace zeroday::maintenance {

// Windows system health tools (PLAN.md section 14). Two fixed allow-lists: READ-ONLY checks (M22)
// and REPAIRS (M23). Each entry is a command id plus, for chkdsk, one validated drive letter, plus,
// for RestoreHealth only, an optional validated local install image. Nothing else can be run.
// Portable policy only: no Qt, no process, no file access. Checks and repairs are resolved by
// separate functions so the read-only entry point can never reach a repair.
enum class CommandId {
    dism_check_health, dism_scan_health, sfc_verify_only, chkdsk_read_only,          // checks (M22)
    dism_restore_health, sfc_scan_now, chkdsk_fix, chkdsk_fix_bad_sectors             // repairs (M23)
};

struct CommandInfo {
    CommandId id;
    std::string_view key;          // stable id used in storage and tests
    std::string_view title;
    std::string_view description;
    std::string_view executable;   // file name inside System32; never a path from the caller
    bool needs_drive;
    bool changes_system;           // false for every check, true for every repair
    bool contacts_windows_update;  // only RestoreHealth without a local source
};

// The four read-only checks. Never contains a repair.
[[nodiscard]] std::span<const CommandInfo> allowed_commands();
// The four repairs (RestoreHealth, sfc /scannow, chkdsk /f, chkdsk /r).
[[nodiscard]] std::span<const CommandInfo> repair_commands();
[[nodiscard]] const CommandInfo& command_info(CommandId id);
[[nodiscard]] bool is_repair(CommandId id);
// Exact, case-sensitive match of a CHECK key; repairs and anything else are nullopt.
[[nodiscard]] std::optional<CommandId> parse_command_id(std::string_view key);
// Exact, case-sensitive match of a REPAIR key; checks and anything else are nullopt.
[[nodiscard]] std::optional<CommandId> parse_repair_id(std::string_view key);
// Either list (for history titles only; never used to start anything).
[[nodiscard]] std::optional<CommandId> parse_any_command_id(std::string_view key);

// Empty when `drive` is exactly one ASCII letter. Not "C:", "C:\\", a path, a UNC name, a volume
// GUID, a number or anything with other characters. Whether the letter is a local fixed volume is
// an operating-system question answered by the platform layer.
[[nodiscard]] std::string drive_letter_problem(std::string_view drive);

// RestoreHealth's optional local repair source (PLAN.md section 14 "advanced option"): an install
// image file (WIM or ESD, with an image index) or the Windows folder of a mounted image. With a
// source the command also gets /LimitAccess, so DISM does not contact Windows Update.
enum class SourceKind { none, wim, esd, folder };
struct RepairSource {
    SourceKind kind = SourceKind::none;
    std::string path;   // "D:\sources\install.wim" or "C:\mount\Windows"; empty for none
    int index = 0;      // 1..999 for wim/esd, 0 otherwise
    bool operator==(const RepairSource&) const = default;
};
[[nodiscard]] std::optional<SourceKind> parse_source_kind(std::string_view name);  // none, wim, esd, folder
[[nodiscard]] std::string_view source_kind_name(SourceKind kind);
// Empty when the source is acceptable as text: an absolute local drive path ("X:\..."), ASCII letters,
// digits, '\', '.', '_' and '-' only (no spaces, quotes, ':' after the drive, '..', UNC or device
// paths), at most 200 characters, the right extension and an index for images. Whether the file
// exists on a local drive is the platform layer's question.
[[nodiscard]] std::string source_problem(const RepairSource& source);

struct ResolvedCommand {
    CommandId id{};
    std::string key;
    std::string executable;               // file name only, e.g. "dism.exe"
    std::vector<std::string> arguments;   // fixed vector; no spaces, quotes or shell characters
    std::string drive;                    // upper-case letter or empty
    bool repair = false;                  // resolved by resolve_repair
    RepairSource source;                  // RestoreHealth only
};

struct ResolveResult {
    std::optional<ResolvedCommand> command;
    std::string problem;                  // why nothing was resolved
};

// Maps an id and a drive letter to the fixed argument vector. Rejects unknown ids, a drive for a
// command that takes none, a missing or malformed drive for chkdsk.
[[nodiscard]] ResolveResult resolve_command(std::string_view key, std::string_view drive);
// The repair counterpart: a repair key, a drive for chkdsk only, a source for RestoreHealth only.
[[nodiscard]] ResolveResult resolve_repair(std::string_view key, std::string_view drive, const RepairSource& source = {});
// "dism.exe /Online /Cleanup-Image /CheckHealth", for logs and display only (never executed as text).
[[nodiscard]] std::string command_text(const ResolvedCommand& command);
// Defence in depth for the platform launcher: false if any argument could be re-split or reinterpreted,
// or if the command is not exactly what resolve_command / resolve_repair produce for its inputs.
[[nodiscard]] bool arguments_are_plain(const ResolvedCommand& command);

// What the confirmation dialog must state before a repair (AGENTS.md "Windows repair tools").
// `system_volume` is whether the chkdsk drive holds the running Windows (chkdsk then schedules the
// repair for the next restart instead of running now).
struct RepairDisclosure {
    std::string command;    // exact command text that will run
    std::string changes;    // what it changes
    std::string duration;   // time estimate
    std::string network;    // Windows Update contact, or offline
    std::string restart;    // restart implications and how to cancel a scheduled check
    std::string stopping;   // whether and when it can be stopped
    std::string power;      // AC power / do not shut down
    std::string answers;    // answers this app gives to the tool's own questions (chkdsk), or empty
    bool contacts_windows_update = false;
    bool schedules_at_restart = false;      // certain (system volume)
    bool may_schedule_at_restart = false;   // chkdsk on another volume that turns out to be in use
    bool needs_update_ack = false;          // the user must tick "contacts Windows Update"
    bool needs_restart_ack = false;         // the user must tick "may be scheduled for restart"
};
[[nodiscard]] RepairDisclosure describe_repair(const ResolvedCommand& command, bool system_volume);

// What the user confirmed. `command_text` is the exact text the dialog showed; it must match the
// command that is about to run, so the UI cannot confirm one thing and start another.
struct Confirmation {
    std::string command_text;
    bool windows_update_acknowledged = false;
    bool restart_acknowledged = false;
};
// Empty when the confirmation covers this repair; otherwise why it does not.
[[nodiscard]] std::string confirmation_problem(const ResolvedCommand& command, bool system_volume, const Confirmation& confirmation);

// chkdsk asks questions on stdin when the volume is in use. The answers are fixed: never force a
// dismount (open files would become invalid); accept scheduling the check for the next restart,
// which the user confirmed. System volume: only the "schedule?" question is asked -> "Y".
// Other volumes: "force a dismount?" -> "N", then "schedule?" -> "Y". Empty for every other command.
[[nodiscard]] std::string chkdsk_answers(CommandId id, bool system_volume);

// When a running tool may be stopped (PLAN.md section 14: repairs "cannot be safely cancelled").
enum class StopPolicy { always, never, until_work_starts };
[[nodiscard]] StopPolicy stop_policy(CommandId id);
[[nodiscard]] std::string stop_explanation(CommandId id);
// True once a line shows the tool has started working on the volume: a number followed by '%'
// (chkdsk prints stage and total percentages in every language). Used for until_work_starts.
[[nodiscard]] bool shows_work_started(std::string_view line);

// Results. The last three are for repairs and are worded only as the tool stated them.
enum class Outcome { no_problems_reported, problems_reported, inconclusive, failed, cancelled, not_started,
                     repairs_reported, not_repaired, scheduled_at_restart };
[[nodiscard]] std::string_view outcome_name(Outcome outcome);
[[nodiscard]] std::optional<Outcome> parse_outcome(std::string_view name);

struct Interpretation {
    Outcome outcome{};
    std::string text;  // plain-language result, worded as the tool stated it
};

// Reads a finished run. `exit_code` is empty when the process never started. The result comes only
// from the exit code as the tool documents it and from the tool's own messages; the app never says
// "fixed" or "healthy" on its own. `lines` are the tool's output lines.
[[nodiscard]] Interpretation interpret_result(CommandId id, std::optional<std::uint32_t> exit_code, bool cancelled,
                                              const std::vector<std::string>& lines);

// A percentage the tool printed on this line (DISM bar, sfc "Verification N% complete", chkdsk
// "Total: N%"), or nullopt. Lines that carry a percentage are progress updates, not log content.
[[nodiscard]] std::optional<int> parse_progress(std::string_view line);

// Turns raw tool output into clean UTF-8 lines. Handles UTF-16LE (sfc writes it, with or without a
// BOM), UTF-8, and a legacy code page supplied by the platform; splits on CR, LF and CRLF (DISM
// redraws progress with bare CR); drops empty lines and control characters; bounds line length.
class OutputDecoder {
public:
    using Legacy = std::function<std::string(std::string_view)>;
    using Sink = std::function<void(std::string&&)>;
    explicit OutputDecoder(Legacy legacy = {}, std::size_t max_line_bytes = 1000);

    void feed(std::string_view bytes, const Sink& sink);
    void finish(const Sink& sink);
    [[nodiscard]] bool utf16() const { return mode_ == Mode::utf16le; }

private:
    enum class Mode { unknown, narrow, utf16le };
    void detect(bool final, const Sink& sink);
    void consume_narrow(std::string_view bytes, const Sink& sink);
    void consume_utf16(std::string_view bytes, const Sink& sink);
    void add_codepoint(char32_t cp, const Sink& sink);
    void end_line(const Sink& sink);

    Legacy legacy_;
    std::size_t max_line_;
    Mode mode_ = Mode::unknown;
    std::string head_;          // bytes held until the encoding is known
    std::string line_;          // narrow: raw bytes; utf16: UTF-8
    std::string carry_;         // utf16: odd trailing byte
    char16_t high_surrogate_ = 0;
    bool truncated_ = false;
};

} // namespace zeroday::maintenance
