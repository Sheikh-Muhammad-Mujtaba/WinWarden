#include "core/cleanup_policy.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace zeroday::cleanup {
namespace {

constexpr std::int64_t kSecondsPerDay = 24 * 60 * 60;
constexpr std::size_t kMaxIdLength = 64;
constexpr std::string_view kExecutableSuffix = ".exe";

constexpr std::array<std::string_view, 4> kProfileVariables{"LOCALAPPDATA", "APPDATA", "USERPROFILE", "TEMP"};
constexpr std::array<std::string_view, 3> kSystemVariables{"WINDIR", "PROGRAMDATA", "ZERODAY_DATA"};

// Exact names (lower case) that hold settings, credentials or extension state.
constexpr std::array<std::string_view, 20> kProtectedNames{
    "settings.json", "keybindings.json", "mcp.json", ".mcp.json", ".credentials.json", "credentials.json", "credentials",
    "auth.json", "config.toml", "config.json", ".claude.json", ".env", "login data", "cookies", "local state",
    "web data", "preferences", "secure preferences", "storage.json", "known_hosts"};
// Patterns (lower case) for keys, certificates and VS Code-style state databases.
constexpr std::array<std::string_view, 9> kProtectedPatterns{
    "*.pem", "*.key", "*.pfx", "*.p12", "id_rsa*", "id_ed25519*", "id_ecdsa*", "*.vscdb", "*.vscdb.backup"};

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), lower);
    return out;
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && equals_ignore_case(text.substr(text.size() - suffix.size()), suffix);
}

bool valid_id(std::string_view id) {
    if (id.empty() || id.size() > kMaxIdLength) return false;
    const auto ok = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'; };
    return std::all_of(id.begin(), id.end(), ok) && id.front() != '.' && id.front() != '-';
}

bool valid_segment(std::string_view segment) {
    if (segment.empty() || segment == "." || segment == "..") return false;
    constexpr std::string_view kForbidden = ":%\"<>|";
    return segment.find_first_of(kForbidden) == std::string_view::npos && segment.back() != ' ' && segment.back() != '.';
}

bool valid_glob(std::string_view glob) {
    return !glob.empty() && glob != "." && glob != ".." && glob.find_first_of("/\\:") == std::string_view::npos;
}

bool valid_group(View view, std::string_view group) {
    static const std::set<std::string_view> caches{"system", "browser", "developer", "ai", "packages", "apps"};
    static const std::set<std::string_view> logs{"windows", "apps", "zeroday"};
    switch (view) {
    case View::caches: return caches.count(group) > 0;
    case View::logs: return logs.count(group) > 0;
    case View::history: return group == "ai" || group == "developer";
    }
    return false;
}

bool glob_match_lower(std::string_view pattern, std::string_view name) {
    // Iterative wildcard match with single backtracking point; linear in practice.
    std::size_t p = 0, n = 0, star = std::string_view::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(name[n]))) { ++p; ++n; }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = n; }
        else if (star != std::string_view::npos) { p = star + 1; n = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

} // namespace

std::optional<Tier> parse_tier(std::string_view text) {
    if (text == "cache") return Tier::cache;
    if (text == "regenerable") return Tier::regenerable;
    if (text == "history") return Tier::history;
    if (text == "report_only") return Tier::report_only;
    return std::nullopt;
}

std::optional<View> parse_view(std::string_view text) {
    if (text == "caches") return View::caches;
    if (text == "history") return View::history;
    if (text == "logs") return View::logs;
    return std::nullopt;
}

std::optional<Source> parse_source(std::string_view text) {
    if (text.empty() || text == "folder") return Source::folder;
    if (text == "recycle_bin") return Source::recycle_bin;
    return std::nullopt;
}

std::string_view tier_name(Tier tier) {
    switch (tier) {
    case Tier::cache: return "cache";
    case Tier::regenerable: return "regenerable";
    case Tier::history: return "history";
    case Tier::report_only: return "report_only";
    }
    return "cache";
}

std::string_view view_name(View view) {
    switch (view) {
    case View::caches: return "caches";
    case View::history: return "history";
    case View::logs: return "logs";
    }
    return "caches";
}

bool is_profile_variable(std::string_view name) {
    return std::find(kProfileVariables.begin(), kProfileVariables.end(), name) != kProfileVariables.end();
}

bool is_known_variable(std::string_view name) {
    return is_profile_variable(name) || std::find(kSystemVariables.begin(), kSystemVariables.end(), name) != kSystemVariables.end();
}

bool has_wildcard(std::string_view text) { return text.find_first_of("*?") != std::string_view::npos; }

std::optional<Template> parse_template(std::string_view path, std::string* error) {
    const auto fail = [error](const char* message) -> std::optional<Template> {
        if (error) *error = message;
        return std::nullopt;
    };
    if (path.size() < 3 || path.front() != '%') return fail("Path must start with a %VARIABLE%");
    const auto close = path.find('%', 1);
    if (close == std::string_view::npos || close == 1) return fail("Path variable is not closed");
    Template result;
    result.variable = std::string(path.substr(1, close - 1));
    if (!is_known_variable(result.variable)) return fail("Unknown path variable");
    auto rest = path.substr(close + 1);
    if (rest.empty()) return result;
    if (rest.front() != '\\' && rest.front() != '/') return fail("A separator must follow the variable");
    rest.remove_prefix(1);
    while (true) {
        const auto cut = rest.find_first_of("\\/");
        const auto segment = rest.substr(0, cut);
        if (!valid_segment(segment)) return fail("Path has an empty, relative or invalid segment");
        result.segments.emplace_back(segment);
        if (cut == std::string_view::npos) break;
        rest.remove_prefix(cut + 1);
    }
    return result;
}

std::optional<Template> expand(std::string_view path, const Variables& variables) {
    auto parsed = parse_template(path);
    if (!parsed) return std::nullopt;
    const auto found = variables.find(parsed->variable);
    if (found == variables.end() || found->second.empty()) return std::nullopt;
    std::string root = found->second;
    std::replace(root.begin(), root.end(), '\\', '/');
    while (root.size() > 1 && root.back() == '/' && !(root.size() == 3 && root[1] == ':')) root.pop_back();
    parsed->variable = std::move(root);
    return parsed;
}

bool glob_match(std::string_view pattern, std::string_view name) { return glob_match_lower(pattern, name); }

bool matches_any(const std::vector<std::string>& patterns, std::string_view name) {
    return std::any_of(patterns.begin(), patterns.end(), [name](const std::string& p) { return glob_match(p, name); });
}

bool is_protected_name(std::string_view name) {
    const auto low = lowered(name);
    if (std::find(kProtectedNames.begin(), kProtectedNames.end(), low) != kProtectedNames.end()) return true;
    return std::any_of(kProtectedPatterns.begin(), kProtectedPatterns.end(), [&low](std::string_view p) { return glob_match_lower(p, low); });
}

bool rule_matches(const Rule& rule, std::string_view name) {
    return !is_protected_name(name) && matches_any(rule.include, name) && !matches_any(rule.exclude, name);
}

std::int64_t age_days(std::int64_t modified_unix, std::int64_t now_unix) {
    return modified_unix >= now_unix ? 0 : (now_unix - modified_unix) / kSecondsPerDay;
}

bool old_enough(std::int64_t modified_unix, std::int64_t now_unix, int min_age_days) {
    return min_age_days <= 0 || age_days(modified_unix, now_unix) >= min_age_days;
}

bool default_selected(Tier tier, View view) {
    return view == View::caches && (tier == Tier::cache || tier == Tier::regenerable);
}

bool actionable(Tier tier) { return tier != Tier::report_only; }

bool measured(const Rule& rule) { return !(rule.tier == Tier::report_only && rule.view == View::caches); }

std::vector<std::string> running_owners(const Rule& rule, const std::vector<std::string>& running) {
    std::vector<std::string> owners;
    for (const auto& process : rule.processes)
        if (std::any_of(running.begin(), running.end(), [&process](const std::string& r) { return equals_ignore_case(r, process); }))
            owners.push_back(process);
    return owners;
}

std::vector<Issue> validate(const Rule& rule) {
    std::vector<Issue> issues;
    const auto add = [&issues, &rule](std::string message) { issues.push_back({rule.id, std::move(message)}); };
    if (!valid_id(rule.id)) add("id must be 1-64 characters of a-z, 0-9, '.', '_' or '-'");
    if (rule.app.empty()) add("app is required");
    if (!valid_group(rule.view, rule.group)) add("group '" + rule.group + "' is not valid for view " + std::string(view_name(rule.view)));
    if (rule.provenance.empty()) add("provenance note is required");
    if (rule.tier == Tier::report_only && rule.guidance.empty()) add("report_only rules need guidance text");
    if (rule.view == View::history && rule.tier != Tier::history) add("history view rules must use the history tier");
    if (rule.min_age_days < 0 || rule.min_age_days > kMaxMinAgeDays) add("min_age_days must be between 0 and 3650");
    if (rule.source == Source::recycle_bin) {
        if (!rule.paths.empty()) add("recycle_bin rules take no path");
        if (rule.view != View::caches || rule.tier != Tier::cache) add("recycle_bin rules belong to the caches view with the cache tier");
    } else if (rule.paths.empty()) {
        add("folder rules need at least one path");
    } else {
        for (const auto& path : rule.paths) {
            std::string error;
            const auto parsed = parse_template(path, &error);
            if (!parsed) { add("path '" + path + "': " + error); continue; }
            const bool profile = is_profile_variable(parsed->variable);
            if (parsed->variable == "ZERODAY_DATA" && !(rule.view == View::logs && rule.group == "zeroday"))
                add("%ZERODAY_DATA% is only for this app's own logs");
            else if (!profile && rule.view != View::logs && rule.tier != Tier::report_only)
                add("caches and history rules must stay inside the user profile");
            if (rule.group == "zeroday" && parsed->variable != "ZERODAY_DATA") add("zeroday logs must use %ZERODAY_DATA%");
            if (!parsed->segments.empty() && has_wildcard(parsed->segments.front()) && !profile)
                add("first segment below a system folder cannot be a wildcard");
        }
    }
    if (rule.include.empty()) add("include needs at least one glob");
    for (const auto& glob : rule.include) {
        if (!valid_glob(glob)) add("include glob '" + glob + "' is invalid");
        else if (!has_wildcard(glob) && is_protected_name(glob)) add("include glob '" + glob + "' names a protected file");
    }
    for (const auto& glob : rule.exclude)
        if (!valid_glob(glob)) add("exclude glob '" + glob + "' is invalid");
    for (const auto& process : rule.processes)
        if (process.size() <= kExecutableSuffix.size() || !ends_with_ignore_case(process, kExecutableSuffix) ||
            process.find_first_of("/\\:*?") != std::string::npos)
            add("process '" + process + "' must be an executable file name such as Code.exe");
    return issues;
}

std::vector<Issue> validate(const Catalog& catalog) {
    std::vector<Issue> issues;
    if (catalog.schema != kSchema) issues.push_back({{}, "schema must be '" + std::string(kSchema) + "'"});
    if (catalog.version < 1) issues.push_back({{}, "version must be 1 or higher"});
    if (catalog.provenance.empty()) issues.push_back({{}, "catalog provenance is required"});
    if (catalog.rules.empty()) issues.push_back({{}, "catalog has no rules"});
    std::set<std::string> ids;
    for (const auto& rule : catalog.rules) {
        if (!ids.insert(rule.id).second) issues.push_back({rule.id, "duplicate id"});
        auto rule_issues = validate(rule);
        issues.insert(issues.end(), rule_issues.begin(), rule_issues.end());
    }
    return issues;
}

} // namespace zeroday::cleanup
