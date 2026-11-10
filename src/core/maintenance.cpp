#include "core/maintenance.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace zeroday::maintenance {
namespace {

constexpr std::array<CommandInfo, 4> kCommands{{
    {CommandId::dism_check_health, "dism_check_health", "Component store quick check",
     "DISM /Online /Cleanup-Image /CheckHealth. Reads the flags Windows already recorded; takes seconds.",
     "dism.exe", false, false, false},
    {CommandId::dism_scan_health, "dism_scan_health", "Component store full scan",
     "DISM /Online /Cleanup-Image /ScanHealth. Scans the component store without repairing; can take many minutes.",
     "dism.exe", false, false, false},
    {CommandId::sfc_verify_only, "sfc_verify_only", "System file check (verify only)",
     "sfc /verifyonly. Compares protected system files with Windows' own copies and repairs nothing.",
     "sfc.exe", false, false, false},
    {CommandId::chkdsk_read_only, "chkdsk_read_only", "Disk check (read-only)",
     "chkdsk X: with no repair switches. Reports file system problems on one local drive and fixes nothing.",
     "chkdsk.exe", true, false, false},
}};

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool has(std::string_view text, std::string_view needle) {
    if (needle.empty() || text.size() < needle.size()) return false;
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return lower(a) == lower(b); }) != text.end();
}
bool any_line_has(const std::vector<std::string>& lines, std::string_view needle) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return has(l, needle); });
}

std::string hex(std::uint32_t value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) text.push_back(digits[(value >> shift) & 0xF]);
    return text;
}

std::string last_error_line(const std::vector<std::string>& lines) {
    // The newest line that mentions an error, plus the line after it (DISM prints the reason there).
    for (std::size_t i = lines.size(); i-- > 0;) {
        if (!has(lines[i], "error")) continue;
        std::string text = lines[i];
        if (i + 1 < lines.size()) text += " " + lines[i + 1];
        return text.size() > 300 ? text.substr(0, 300) : text;
    }
    return {};
}

enum class Said { nothing, clean, problems, failed };

Said dism_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "No component store corruption detected")) return Said::clean;
    if (any_line_has(lines, "component store is repairable") || any_line_has(lines, "component store cannot be repaired"))
        return Said::problems;
    return Said::nothing;
}
Said sfc_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "did not find any integrity violations")) return Said::clean;
    if (any_line_has(lines, "found integrity violations") || any_line_has(lines, "found corrupt files")) return Said::problems;
    if (any_line_has(lines, "could not perform the requested operation") || any_line_has(lines, "system repair pending"))
        return Said::failed;
    return Said::nothing;
}
Said chkdsk_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "found no problems")) return Said::clean;
    if (any_line_has(lines, "found problems") || any_line_has(lines, "errors found") ||
        any_line_has(lines, "corruption in the file system") || any_line_has(lines, "found one or more errors"))
        return Said::problems;
    return Said::nothing;
}

bool valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        std::size_t extra = 0;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) extra = 2;
        else if (c >= 0xF0 && c <= 0xF4) extra = 3;
        else return false;
        if (i + extra >= text.size() && extra != 0) return false;
        for (std::size_t k = 1; k <= extra; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        i += extra + 1;
    }
    return true;
}

std::string latin1_to_utf8(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x80) {
            out.push_back(c);
        } else {
            out.push_back(static_cast<char>(0xC0 | (u >> 6)));
            out.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        }
    }
    return out;
}

} // namespace

std::span<const CommandInfo> allowed_commands() { return kCommands; }

const CommandInfo& command_info(CommandId id) {
    for (const auto& info : kCommands)
        if (info.id == id) return info;
    return kCommands[0];
}

std::optional<CommandId> parse_command_id(std::string_view key) {
    for (const auto& info : kCommands)
        if (info.key == key) return info.id;
    return std::nullopt;
}

std::string drive_letter_problem(std::string_view drive) {
    if (drive.empty()) return "Choose a drive letter.";
    if (drive.size() != 1) return "A drive must be given as a single letter such as C.";
    const auto c = static_cast<unsigned char>(drive[0]);
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return "A drive must be a letter from A to Z.";
    return {};
}

ResolveResult resolve_command(std::string_view key, std::string_view drive) {
    const auto id = parse_command_id(key);
    if (!id) return {std::nullopt, "That command is not on the allow-list."};
    const auto& info = command_info(*id);
    ResolvedCommand command;
    command.id = *id;
    command.key = std::string(info.key);
    command.executable = std::string(info.executable);
    if (info.needs_drive) {
        if (const auto problem = drive_letter_problem(drive); !problem.empty()) return {std::nullopt, problem};
        command.drive = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(drive[0]))));
    } else if (!drive.empty()) {
        return {std::nullopt, "This command does not take a drive."};
    }
    switch (*id) {
    case CommandId::dism_check_health: command.arguments = {"/Online", "/Cleanup-Image", "/CheckHealth"}; break;
    case CommandId::dism_scan_health: command.arguments = {"/Online", "/Cleanup-Image", "/ScanHealth"}; break;
    case CommandId::sfc_verify_only: command.arguments = {"/verifyonly"}; break;
    case CommandId::chkdsk_read_only: command.arguments = {command.drive + ":"}; break;
    }
    return {std::move(command), {}};
}

std::string command_text(const ResolvedCommand& command) {
    std::string text = command.executable;
    for (const auto& argument : command.arguments) text += " " + argument;
    return text;
}

bool arguments_are_plain(const ResolvedCommand& command) {
    const auto expected = resolve_command(command.key, command.drive);
    if (!expected.command || expected.command->arguments != command.arguments || expected.command->executable != command.executable ||
        expected.command->drive != command.drive)
        return false;
    for (const auto& argument : command.arguments) {
        if (argument.empty()) return false;
        for (const char c : argument) {
            const auto u = static_cast<unsigned char>(c);
            if (!(std::isalnum(u) || c == '/' || c == '-' || c == ':')) return false;
        }
    }
    return true;
}

std::string_view outcome_name(Outcome outcome) {
    switch (outcome) {
    case Outcome::no_problems_reported: return "no_problems_reported";
    case Outcome::problems_reported: return "problems_reported";
    case Outcome::inconclusive: return "inconclusive";
    case Outcome::failed: return "failed";
    case Outcome::cancelled: return "cancelled";
    case Outcome::not_started: return "not_started";
    }
    return "failed";
}

std::optional<Outcome> parse_outcome(std::string_view name) {
    for (const auto o : {Outcome::no_problems_reported, Outcome::problems_reported, Outcome::inconclusive, Outcome::failed,
                         Outcome::cancelled, Outcome::not_started})
        if (outcome_name(o) == name) return o;
    return std::nullopt;
}

Interpretation interpret_result(CommandId id, std::optional<std::uint32_t> exit_code, bool cancelled,
                                const std::vector<std::string>& lines) {
    const auto& info = command_info(id);
    const std::string tool(info.executable.substr(0, info.executable.size() - 4));
    if (cancelled)
        return {Outcome::cancelled, "Stopped before " + tool + " finished, so there is no result. This check does not change Windows; run it again to get a result."};
    if (!exit_code)
        return {Outcome::not_started, "The tool did not start, so there is no result. Nothing on this computer was changed."};
    const auto code = *exit_code;
    const std::string code_text = "exit code " + std::to_string(code) + " (" + hex(code) + ")";

    if (id == CommandId::chkdsk_read_only) {
        const auto said = chkdsk_said(lines);
        switch (code) {
        case 0:
            return {Outcome::no_problems_reported, "chkdsk finished with exit code 0, which it documents as no errors found. Read-only run; nothing was repaired."};
        case 1:
            return {Outcome::problems_reported, "chkdsk finished with exit code 1 (errors found and fixed). A read-only run should not repair anything; read the log."};
        case 2:
            return {Outcome::inconclusive, "chkdsk finished with exit code 2 (it documents this as cleanup performed, or not performed because repairs were not requested). That is not an error report; read the log."};
        case 3:
            if (said == Said::clean) return {Outcome::no_problems_reported, "chkdsk printed that it found no problems (exit code 3). Read the log."};
            if (said == Said::problems)
                return {Outcome::problems_reported, "chkdsk reported problems on this drive (exit code 3: errors were not fixed because this was a read-only run). Nothing was repaired."};
            return {Outcome::failed, "chkdsk finished with exit code 3 (it documents this as: could not check the disk, or errors were not fixed). Read the log."};
        default: break;
        }
        return {Outcome::failed, "chkdsk finished with " + code_text + ", which it does not document as a result. Read the log."};
    }

    const bool is_sfc = id == CommandId::sfc_verify_only;
    const Said said = is_sfc ? sfc_said(lines) : dism_said(lines);
    const std::string quoted = is_sfc ? "sfc" : "DISM";
    if (said == Said::problems) {
        std::string text = quoted + " reported ";
        text += is_sfc ? "integrity violations (details are in CBS.log)" : "a component store problem";
        text += code == 0 ? "." : " (" + code_text + ").";
        text += " Nothing was repaired by this check.";
        return {Outcome::problems_reported, text};
    }
    if (said == Said::failed) return {Outcome::failed, "sfc could not perform the verification (" + code_text + "). Read the log."};
    if (code != 0) {
        auto text = quoted + " did not finish: " + code_text + ".";
        if (const auto error = last_error_line(lines); !error.empty()) text += " Last error line: " + error;
        return {Outcome::failed, text};
    }
    if (said == Said::clean) {
        return {Outcome::no_problems_reported,
                is_sfc ? "sfc reported that it did not find any integrity violations."
                       : "DISM reported that no component store corruption was detected."};
    }
    return {Outcome::inconclusive, quoted + " finished with exit code 0 but printed no result line this app recognises. Read the log."};
}

std::optional<int> parse_progress(std::string_view line) {
    const auto number_before = [](std::string_view text, std::size_t end) -> std::optional<int> {
        std::size_t begin = end;
        while (begin > 0 && (std::isdigit(static_cast<unsigned char>(text[begin - 1])) || text[begin - 1] == '.')) --begin;
        if (begin == end) return std::nullopt;
        int whole = 0;
        for (auto i = begin; i < end && text[i] != '.'; ++i) {
            whole = whole * 10 + (text[i] - '0');
            if (whole > 100) return std::nullopt;
        }
        return whole;
    };
    const auto pos = line.find('%');
    if (pos == std::string_view::npos) {
        const auto word = line.find(" percent completed");
        if (word == std::string_view::npos) return std::nullopt;
        return number_before(line, word);
    }
    // DISM: "[====   12.5%   ]"
    if (line.front() == '[' && line.back() == ']') return number_before(line, pos);
    // chkdsk: "Progress: 5 of 100 done; Stage: 3%; Total: 1%"
    if (const auto total = line.find("Total:"); total != std::string_view::npos) {
        const auto percent = line.find('%', total);
        if (percent != std::string_view::npos) return number_before(line, percent);
    }
    // sfc: "Verification 12% complete."
    if (has(line.substr(pos), "% complete")) return number_before(line, pos);
    return std::nullopt;
}

OutputDecoder::OutputDecoder(Legacy legacy, std::size_t max_line_bytes) : legacy_(std::move(legacy)), max_line_(max_line_bytes) {}

void OutputDecoder::feed(std::string_view bytes, const Sink& sink) {
    if (mode_ == Mode::unknown) {
        head_.append(bytes);
        detect(false, sink);
        return;
    }
    if (mode_ == Mode::utf16le) consume_utf16(bytes, sink);
    else consume_narrow(bytes, sink);
}

void OutputDecoder::detect(bool final, const Sink& sink) {
    const auto b = [&](std::size_t i) { return static_cast<unsigned char>(head_[i]); };
    std::size_t skip = 0;
    Mode mode = Mode::unknown;
    if (head_.size() >= 2 && b(0) == 0xFF && b(1) == 0xFE) {
        mode = Mode::utf16le;
        skip = 2;
    } else if (head_.size() >= 3 && b(0) == 0xEF && b(1) == 0xBB && b(2) == 0xBF) {
        mode = Mode::narrow;
        skip = 3;
    } else if (head_.size() >= 2 && b(1) == 0 && b(0) != 0) {
        mode = Mode::utf16le;
    } else if (!final && !head_.empty() && b(0) == 0xEF && head_.size() < 3) {
        return;  // maybe a UTF-8 BOM
    } else if (!final && head_.size() < 2) {
        return;  // not enough bytes to decide
    } else if (!head_.empty()) {
        mode = Mode::narrow;
    } else {
        return;
    }
    mode_ = mode;
    const std::string pending = head_.substr(skip);
    head_.clear();
    if (mode_ == Mode::utf16le) consume_utf16(pending, sink);
    else consume_narrow(pending, sink);
}

void OutputDecoder::consume_narrow(std::string_view bytes, const Sink& sink) {
    for (const char c : bytes) {
        if (c == '\n' || c == '\r') {
            end_line(sink);
            continue;
        }
        if (c == '\0') continue;
        if (line_.size() >= max_line_) {
            truncated_ = true;
            continue;
        }
        line_.push_back(c);
    }
}

void OutputDecoder::consume_utf16(std::string_view bytes, const Sink& sink) {
    std::string data = std::move(carry_);
    carry_.clear();
    data.append(bytes);
    const auto count = data.size() / 2;
    for (std::size_t i = 0; i < count; ++i) {
        const auto unit = static_cast<char16_t>(static_cast<unsigned char>(data[2 * i]) |
                                                (static_cast<unsigned char>(data[2 * i + 1]) << 8));
        if (high_surrogate_ != 0) {
            const auto high = high_surrogate_;
            high_surrogate_ = 0;
            if (unit >= 0xDC00 && unit <= 0xDFFF) {
                add_codepoint(0x10000U + ((static_cast<char32_t>(high) - 0xD800U) << 10) + (static_cast<char32_t>(unit) - 0xDC00U), sink);
                continue;
            }
            add_codepoint(0xFFFD, sink);
        }
        if (unit >= 0xD800 && unit <= 0xDBFF) {
            high_surrogate_ = unit;
            continue;
        }
        if (unit >= 0xDC00 && unit <= 0xDFFF) {
            add_codepoint(0xFFFD, sink);
            continue;
        }
        add_codepoint(unit, sink);
    }
    if (data.size() % 2 != 0) carry_.push_back(data.back());
}

void OutputDecoder::add_codepoint(char32_t cp, const Sink& sink) {
    if (cp == U'\n' || cp == U'\r') {
        end_line(sink);
        return;
    }
    if (cp == 0) return;
    if (line_.size() >= max_line_) {
        truncated_ = true;
        return;
    }
    if (cp < 0x80) {
        line_.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        line_.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        line_.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        line_.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void OutputDecoder::end_line(const Sink& sink) {
    std::string text = std::move(line_);
    line_.clear();
    const bool cut = truncated_;
    truncated_ = false;
    if (mode_ == Mode::narrow && !valid_utf8(text)) text = legacy_ ? legacy_(text) : latin1_to_utf8(text);
    for (auto& c : text)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text.empty()) return;
    if (cut) text += " [line shortened]";
    sink(std::move(text));
}

void OutputDecoder::finish(const Sink& sink) {
    if (mode_ == Mode::unknown) detect(true, sink);
    if (high_surrogate_ != 0) {
        high_surrogate_ = 0;
        add_codepoint(0xFFFD, sink);
    }
    carry_.clear();
    end_line(sink);
}

} // namespace zeroday::maintenance
