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

// Windows system health tools (PLAN.md section 14). This is the fixed allow-list of READ-ONLY
// commands: a command id plus, for chkdsk, one validated drive letter. Nothing else can be run.
// Portable policy only: no Qt, no process, no file access. Repairs (RestoreHealth, sfc /scannow,
// chkdsk /f and /r) are not in this list; they arrive with their own confirmation in a later
// milestone.
enum class CommandId { dism_check_health, dism_scan_health, sfc_verify_only, chkdsk_read_only };

struct CommandInfo {
    CommandId id;
    std::string_view key;          // stable id used in storage and tests
    std::string_view title;
    std::string_view description;
    std::string_view executable;   // file name inside System32; never a path from the caller
    bool needs_drive;
    bool changes_system;           // always false in this list
    bool contacts_windows_update;  // always false in this list (read-only checks stay local)
};

[[nodiscard]] std::span<const CommandInfo> allowed_commands();
[[nodiscard]] const CommandInfo& command_info(CommandId id);
// Exact, case-sensitive match of the stable key; anything else is nullopt.
[[nodiscard]] std::optional<CommandId> parse_command_id(std::string_view key);

// Empty when `drive` is exactly one ASCII letter. Not "C:", "C:\\", a path, a UNC name, a volume
// GUID, a number or anything with other characters. Whether the letter is a local fixed volume is
// an operating-system question answered by the platform layer.
[[nodiscard]] std::string drive_letter_problem(std::string_view drive);

struct ResolvedCommand {
    CommandId id{};
    std::string key;
    std::string executable;               // file name only, e.g. "dism.exe"
    std::vector<std::string> arguments;   // fixed vector; no spaces, quotes or shell characters
    std::string drive;                    // upper-case letter or empty
};

struct ResolveResult {
    std::optional<ResolvedCommand> command;
    std::string problem;                  // why nothing was resolved
};

// Maps an id and a drive letter to the fixed argument vector. Rejects unknown ids, a drive for a
// command that takes none, a missing or malformed drive for chkdsk.
[[nodiscard]] ResolveResult resolve_command(std::string_view key, std::string_view drive);
// "dism.exe /Online /Cleanup-Image /CheckHealth", for logs and display only (never executed as text).
[[nodiscard]] std::string command_text(const ResolvedCommand& command);
// Defence in depth for the platform launcher: false if any argument could be re-split or reinterpreted.
[[nodiscard]] bool arguments_are_plain(const ResolvedCommand& command);

enum class Outcome { no_problems_reported, problems_reported, inconclusive, failed, cancelled, not_started };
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
