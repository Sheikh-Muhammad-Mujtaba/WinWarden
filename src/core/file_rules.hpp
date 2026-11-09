#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace zeroday {

// Name/location heuristics for local files. Results are review prompts, never verdicts.
struct FileRuleResult {
    std::string rule_id;
    std::string evidence;     // evidence grade, e.g. "on-disk" or "persistence"
    std::string explanation;
    bool name_only{false};    // true when only the file name/location triggered the rule
};

// `path` is UTF-8 with either separator. Returns nothing when no rule applies.
[[nodiscard]] std::optional<FileRuleResult> classify_local_file(std::string_view path);

// True for Windows-maintained system folders (WinSxS, System32, SysWOW64, servicing).
[[nodiscard]] bool is_windows_system_location(std::string_view path);

// Lowercase ASCII file-name helpers exposed for tests.
[[nodiscard]] bool is_user_launchable_extension(std::string_view extension);
[[nodiscard]] bool has_bidi_control(std::string_view utf8_name);

} // namespace zeroday
