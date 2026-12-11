#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Storage cleanup rule catalog (PLAN.md §9). Portable policy only: rule and tier
// types, catalog validation, path-template expansion, glob and age matching and
// default selections. Nothing here touches the file system or deletes anything.
namespace zeroday::cleanup {

// Safety tier of a rule. `report_only` is never actionable.
enum class Tier { cache, regenerable, history, report_only };
// Which page view lists the rule.
enum class View { caches, history, logs };
// Where the size comes from: a folder walk or the shell's Recycle Bin query.
enum class Source { folder, recycle_bin };

[[nodiscard]] std::optional<Tier> parse_tier(std::string_view text);
[[nodiscard]] std::optional<View> parse_view(std::string_view text);
[[nodiscard]] std::optional<Source> parse_source(std::string_view text);
[[nodiscard]] std::string_view tier_name(Tier tier);
[[nodiscard]] std::string_view view_name(View view);

struct Rule {
    std::string id;
    std::string app;
    View view{View::caches};
    std::string group;          // caches: system/browser/developer/ai/packages; logs: windows/apps/zeroday; history: ai
    Tier tier{Tier::cache};
    Source source{Source::folder};
    std::vector<std::string> paths;  // templates, e.g. "%APPDATA%\\Code\\Cache"; none for recycle_bin
    std::vector<std::string> include{"*"};  // file-name globs
    std::vector<std::string> exclude;       // file-name globs
    bool recursive{true};
    // false: shown with guidance only, never sized (for example WinSxS, whose hard links
    // shared with System32 would make a summed size misleading).
    bool measure{true};
    int min_age_days{0};
    std::vector<std::string> processes;     // owning executables, e.g. "Code.exe"
    bool verified{false};      // path seen on the development PC when the rule was written
    std::string provenance;
    std::string guidance;      // shown for report_only rules and as a hint for others
};

struct Catalog {
    std::string schema;
    int version{0};
    std::string updated;
    std::string provenance;
    std::vector<Rule> rules;
};

inline constexpr std::string_view kSchema = "zeroday.cleanup-rules";
inline constexpr int kMaxMinAgeDays = 3650;

struct Issue {
    std::string rule_id;  // empty for catalog-level problems
    std::string message;
};

// Returns every problem found; an empty list means the catalog may be used.
[[nodiscard]] std::vector<Issue> validate(const Catalog& catalog);
[[nodiscard]] std::vector<Issue> validate(const Rule& rule);

// Template variables a rule path may start with.
[[nodiscard]] bool is_profile_variable(std::string_view name);  // LOCALAPPDATA, APPDATA, USERPROFILE, TEMP
[[nodiscard]] bool is_known_variable(std::string_view name);    // plus WINDIR, PROGRAMDATA, ZERODAY_DATA

// A template split into its variable and the path segments below it. Segments
// may hold `*`/`?` wildcards that match one folder name each.
struct Template {
    std::string variable;
    std::vector<std::string> segments;
};
[[nodiscard]] std::optional<Template> parse_template(std::string_view path, std::string* error = nullptr);

using Variables = std::map<std::string, std::string>;
// Expands a template against `variables`. Returns nothing when the variable is
// unknown or empty. Wildcard segments are kept as they are; separators become '/'.
[[nodiscard]] std::optional<Template> expand(std::string_view path, const Variables& variables);
[[nodiscard]] bool has_wildcard(std::string_view text);

// Case-insensitive (ASCII) glob over one file name: `*` any run, `?` one character.
[[nodiscard]] bool glob_match(std::string_view pattern, std::string_view name);
[[nodiscard]] bool matches_any(const std::vector<std::string>& patterns, std::string_view name);
// Whether `name` passes the rule's include and exclude globs and is not protected.
[[nodiscard]] bool rule_matches(const Rule& rule, std::string_view name);

// Credentials, settings and configuration that cleanup never counts or touches
// (settings.json, keybindings, MCP config, auth tokens, keys...).
[[nodiscard]] bool is_protected_name(std::string_view name);

// Whole days between `modified_unix` and `now_unix` (0 when in the future).
[[nodiscard]] std::int64_t age_days(std::int64_t modified_unix, std::int64_t now_unix);
[[nodiscard]] bool old_enough(std::int64_t modified_unix, std::int64_t now_unix, int min_age_days);

// Default selection (§9): cache and regenerable rules in the caches view are
// selected; history, logs and report_only items never are.
[[nodiscard]] bool default_selected(Tier tier, View view);
[[nodiscard]] bool actionable(Tier tier);
// Whether the rule's folders are sized. Report-only rules are sized too (read-only, never
// selectable) so the page shows where the space is; `measure: false` rules are not.
[[nodiscard]] bool measured(const Rule& rule);

// Running owning processes of the rule (case-insensitive executable names).
[[nodiscard]] std::vector<std::string> running_owners(const Rule& rule, const std::vector<std::string>& running);

} // namespace zeroday::cleanup
