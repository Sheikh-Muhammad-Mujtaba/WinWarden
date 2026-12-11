// Cleanup rule catalog tests (PLAN.md §9): validation of bad entries, template
// expansion, glob and age matching, tier defaults and the running-process check.
// Synthetic data only; nothing touches the file system.
#include "core/cleanup_policy.hpp"
#include "core/docker_cleanup.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace zeroday::cleanup;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}

Rule goodRule() {
    Rule rule;
    rule.id = "vscode.cache";
    rule.app = "Visual Studio Code";
    rule.view = View::caches;
    rule.group = "developer";
    rule.tier = Tier::cache;
    rule.paths = {"%APPDATA%\\Code\\Cache"};
    rule.processes = {"Code.exe"};
    rule.provenance = "Synthetic test rule";
    return rule;
}

Catalog goodCatalog() {
    Catalog catalog;
    catalog.schema = std::string(kSchema);
    catalog.version = 1;
    catalog.provenance = "Synthetic";
    catalog.rules = {goodRule()};
    return catalog;
}

bool hasIssue(const std::vector<Issue>& issues, const std::string& needle) {
    for (const auto& issue : issues) if (issue.message.find(needle) != std::string::npos) return true;
    return false;
}

template <typename Change>
bool rejects(Change change, const std::string& needle) {
    auto rule = goodRule();
    change(rule);
    return hasIssue(validate(rule), needle);
}
} // namespace

int main() {
    // Catalog-level validation.
    check(validate(goodCatalog()).empty(), "Valid catalog has no issues");
    {
        auto catalog = goodCatalog();
        catalog.schema = "other";
        catalog.version = 0;
        catalog.provenance.clear();
        const auto issues = validate(catalog);
        check(hasIssue(issues, "schema"), "Wrong schema rejected");
        check(hasIssue(issues, "version"), "Version 0 rejected");
        check(hasIssue(issues, "provenance"), "Missing catalog provenance rejected");
    }
    {
        auto catalog = goodCatalog();
        catalog.rules.push_back(goodRule());
        check(hasIssue(validate(catalog), "duplicate id"), "Duplicate ids rejected");
        catalog.rules.clear();
        check(hasIssue(validate(catalog), "no rules"), "Empty catalog rejected");
    }

    // Rule-level validation: every bad entry is reported.
    check(rejects([](Rule& r) { r.id = "Bad ID"; }, "id must"), "Upper-case id with a space rejected");
    check(rejects([](Rule& r) { r.id = ""; }, "id must"), "Empty id rejected");
    check(rejects([](Rule& r) { r.app.clear(); }, "app is required"), "Missing app rejected");
    check(rejects([](Rule& r) { r.group = "windows"; }, "group"), "Logs group in caches view rejected");
    check(rejects([](Rule& r) { r.provenance.clear(); }, "provenance"), "Missing rule provenance rejected");
    check(rejects([](Rule& r) { r.paths.clear(); }, "at least one path"), "Folder rule without paths rejected");
    check(rejects([](Rule& r) { r.paths = {"C:\\Users\\me\\AppData"}; }, "%VARIABLE%"), "Absolute path rejected");
    check(rejects([](Rule& r) { r.paths = {"%HOMEPATH%\\x"}; }, "Unknown path variable"), "Unknown variable rejected");
    check(rejects([](Rule& r) { r.paths = {"%APPDATA%\\..\\..\\Windows"}; }, "invalid segment"), "Parent traversal rejected");
    check(rejects([](Rule& r) { r.paths = {"%APPDATA%\\Code\\\\Cache"}; }, "invalid segment"), "Empty segment rejected");
    check(rejects([](Rule& r) { r.paths = {"%APPDATA%Code"}; }, "separator"), "Missing separator rejected");
    check(rejects([](Rule& r) { r.paths = {"%APPDATA%\\C:\\x"}; }, "invalid segment"), "Drive inside a segment rejected");
    check(rejects([](Rule& r) { r.paths = {"%APPDATA"}; }, "not closed"), "Unclosed variable rejected");
    check(rejects([](Rule& r) { r.paths = {"%WINDIR%\\Temp"}; }, "inside the user profile"), "System folder in caches view rejected");
    check(!rejects([](Rule& r) { r.paths = {"%WINDIR%\\WinSxS"}; r.tier = Tier::report_only; r.guidance = "Use DISM"; }, "profile"),
          "System folder allowed for report_only guidance");
    check(rejects([](Rule& r) { r.paths = {"%ZERODAY_DATA%\\logs"}; }, "ZERODAY_DATA"), "App data variable outside zeroday logs rejected");
    check(rejects([](Rule& r) { r.view = View::logs; r.group = "windows"; r.paths = {"%PROGRAMDATA%\\*\\WER"}; }, "wildcard"),
          "Wildcard directly below a system folder rejected");
    check(rejects([](Rule& r) { r.view = View::logs; r.group = "zeroday"; }, "must use %ZERODAY_DATA%"), "zeroday logs outside app data rejected");
    check(rejects([](Rule& r) { r.include.clear(); }, "include needs"), "Empty include rejected");
    check(rejects([](Rule& r) { r.include = {"..\\*"}; }, "include glob"), "Include glob with a path rejected");
    check(rejects([](Rule& r) { r.include = {"settings.json"}; }, "protected"), "Include naming settings.json rejected");
    check(rejects([](Rule& r) { r.exclude = {"a/b"}; }, "exclude glob"), "Exclude glob with a separator rejected");
    check(rejects([](Rule& r) { r.min_age_days = -1; }, "min_age_days"), "Negative age rejected");
    check(rejects([](Rule& r) { r.min_age_days = kMaxMinAgeDays + 1; }, "min_age_days"), "Huge age rejected");
    check(rejects([](Rule& r) { r.processes = {"Code"}; }, "executable"), "Process without .exe rejected");
    check(rejects([](Rule& r) { r.processes = {"C:\\Code.exe"}; }, "executable"), "Process with a path rejected");
    check(rejects([](Rule& r) { r.tier = Tier::report_only; }, "guidance"), "report_only without guidance rejected");
    check(rejects([](Rule& r) { r.view = View::history; r.group = "ai"; }, "history tier"), "History view with cache tier rejected");
    check(rejects([](Rule& r) { r.source = Source::recycle_bin; }, "no path"), "Recycle Bin rule with a path rejected");
    check(rejects([](Rule& r) { r.source = Source::recycle_bin; r.paths.clear(); r.tier = Tier::regenerable; }, "cache tier"),
          "Recycle Bin rule with another tier rejected");
    check(!rejects([](Rule& r) { r.source = Source::recycle_bin; r.paths.clear(); r.processes.clear(); }, ""),
          "Recycle Bin rule without a path is valid");

    // Parsing helpers.
    check(parse_tier("cache") == Tier::cache && parse_tier("report_only") == Tier::report_only && !parse_tier("Cache"), "Tier parsing");
    check(parse_view("logs") == View::logs && !parse_view("all"), "View parsing");
    check(parse_source("") == Source::folder && parse_source("recycle_bin") == Source::recycle_bin && !parse_source("x"), "Source parsing");

    // Template expansion.
    const Variables vars{{"APPDATA", "C:\\Fixture\\Roaming\\"}, {"USERPROFILE", "D:/Fixture/Me"}, {"TEMP", ""}};
    {
        const auto expanded = expand("%APPDATA%\\Code\\Code Cache", vars);
        check(expanded && expanded->variable == "C:/Fixture/Roaming", "Expansion normalizes separators and trailing slash");
        check(expanded && expanded->segments.size() == 2 && expanded->segments[1] == "Code Cache", "Segments keep spaces");
        const auto wild = expand("%USERPROFILE%\\.claude\\*\\x", vars);
        check(wild && wild->segments.size() == 3 && has_wildcard(wild->segments[1]), "Wildcard segment kept for the walker");
        check(!expand("%LOCALAPPDATA%\\x", vars), "Missing variable does not expand");
        check(!expand("%TEMP%", vars), "Empty variable does not expand");
        check(!expand("%APPDATA%\\..\\x", vars), "Traversal never expands");
        const auto bare = expand("%USERPROFILE%", vars);
        check(bare && bare->segments.empty(), "Variable alone expands to its folder");
        const auto drive = expand("%APPDATA%", Variables{{"APPDATA", "C:/"}});
        check(drive && drive->variable == "C:/", "Drive root keeps its slash");
    }

    // Glob matching (file names only, case-insensitive).
    check(glob_match("*", "anything.bin"), "Star matches all");
    check(glob_match("*.jsonl", "Session.JSONL"), "Case-insensitive extension");
    check(!glob_match("*.jsonl", "session.jsonl.bak"), "Suffix must match");
    check(glob_match("*.log.*", "app.log.1") && !glob_match("*.log.*", "app.log"), "Rotated logs");
    check(glob_match("rollout-?.jsonl", "rollout-7.jsonl") && !glob_match("rollout-?.jsonl", "rollout-77.jsonl"), "Question mark matches one");
    check(glob_match("a*b*c", "aXXbYYc") && !glob_match("a*b*c", "aXXbYY"), "Multiple stars backtrack");
    check(glob_match("MEMORY.DMP", "memory.dmp"), "Literal names match case-insensitively");
    check(!glob_match("", "x") && glob_match("", ""), "Empty pattern matches only empty");

    // Protected names are never counted.
    for (const auto* name : {"settings.json", "Keybindings.json", ".credentials.json", "auth.json", "config.toml", "mcp.json",
                             "Login Data", "Cookies", "id_rsa", "server.key", "state.vscdb", ".env"})
        check(is_protected_name(name), std::string("Protected: ") + name);
    for (const auto* name : {"data_0", "f_000001", "session.jsonl", "renderer.log", "settings.json.log"})
        check(!is_protected_name(name), std::string("Not protected: ") + name);
    {
        auto rule = goodRule();
        rule.include = {"*.log", "*.txt"};
        rule.exclude = {"keep-*"};
        check(rule_matches(rule, "main.log") && rule_matches(rule, "notes.TXT"), "Include globs match");
        check(!rule_matches(rule, "keep-me.log"), "Exclude glob wins");
        check(!rule_matches(rule, "image.png"), "Not included");
        rule.include = {"*"};
        check(!rule_matches(rule, "settings.json"), "Protected names are never matched");
    }

    // Age matching.
    constexpr std::int64_t kNow = 1'800'000'000;
    constexpr std::int64_t kDay = 86'400;
    check(age_days(kNow - 30 * kDay, kNow) == 30, "Age in whole days");
    check(age_days(kNow - kDay + 1, kNow) == 0, "Under a day is 0 days");
    check(age_days(kNow + kDay, kNow) == 0, "Future time is age 0");
    check(old_enough(kNow, kNow, 0), "No minimum age: everything counts");
    check(old_enough(kNow - kDay, kNow, 1) && !old_enough(kNow - kDay + 60, kNow, 1), "One-day minimum boundary");
    check(!old_enough(kNow - 29 * kDay, kNow, 30) && old_enough(kNow - 31 * kDay, kNow, 30), "30-day minimum");

    // Tier defaults (§9): caches selected, history/logs/report_only never.
    check(default_selected(Tier::cache, View::caches), "Cache tier selected by default");
    check(default_selected(Tier::regenerable, View::caches), "Regenerable tier selected by default");
    check(!default_selected(Tier::history, View::history), "History tier never pre-selected");
    check(!default_selected(Tier::cache, View::logs), "Logs never pre-selected");
    check(!default_selected(Tier::report_only, View::caches), "report_only never selected");
    check(!actionable(Tier::report_only) && actionable(Tier::history), "Only report_only is not actionable");
    {
        auto rule = goodRule();
        rule.tier = Tier::report_only;
        check(measured(rule), "report_only caches are sized (never selectable)");
        rule.view = View::logs;
        check(measured(rule), "report_only logs are listed with their size");
        rule.measure = false;
        check(!measured(rule), "measure: false keeps a rule guidance only");
    }

    // Running owners (case-insensitive executable names).
    {
        auto rule = goodRule();
        rule.processes = {"Code.exe", "Cursor.exe"};
        const auto owners = running_owners(rule, {"explorer.exe", "code.EXE"});
        check(owners.size() == 1 && owners[0] == "Code.exe", "Running owner detected case-insensitively");
        check(running_owners(rule, {"Code - Insiders.exe"}).empty(), "Different executable is not an owner");
        rule.processes.clear();
        check(running_owners(rule, {"Code.exe"}).empty(), "Rules without owners are never skipped");
    }

    // Docker cleanup policy (owner-approved 2026-12-11): sizes, validation, exact arguments.
    {
        namespace dk = zeroday::docker;
        check(dk::parse_size("0B") == 0u && dk::parse_size("158B") == 158u, "Docker byte sizes");
        check(dk::parse_size("1.114kB") == 1114u && dk::parse_size("77.9MB") == 77900000u && dk::parse_size("2.631GB") == 2631000000u,
              "Docker decimal units");
        check(dk::parse_size("0B (virtual 77.9MB)") == 0u && dk::parse_size("256.5MB (100%)") == 256500000u, "Text after the size is ignored");
        check(!dk::parse_size("N/A") && !dk::parse_size("12 parsecs") && !dk::parse_size("") && !dk::parse_size("-1B"), "Unparseable sizes refused");
        const std::string hex(64, 'a');
        check(dk::valid_object_id(hex) && dk::valid_object_id("sha256:" + hex), "Full object IDs accepted");
        check(!dk::valid_object_id(hex.substr(0, 12)) && !dk::valid_object_id(std::string(63, 'a') + "g") && !dk::valid_object_id("--force"),
              "Short, non-hex and option-like IDs refused");
        check(dk::valid_volume_name("pgdata") && dk::valid_volume_name("app_db-1.0"), "Volume names accepted");
        check(!dk::valid_volume_name("-v") && !dk::valid_volume_name("a b") && !dk::valid_volume_name("a&b") && !dk::valid_volume_name(""),
              "Option-like or shell-like volume names refused");
        check(dk::valid_image_ref("registry:5000/team/app:1.2") && !dk::valid_image_ref("--all") && !dk::valid_image_ref("a b"), "Image references validated");

        dk::Item container; container.kind = dk::Kind::container; container.id = hex; container.running = true;
        check(!dk::blocked_reason(container).empty(), "Running container is not selectable");
        container.running = false;
        check(dk::blocked_reason(container).empty(), "Stopped container is selectable");
        check(dk::removal_args(container) == std::vector<std::string>{"container", "rm", hex}, "Container removed by ID without --force");
        dk::Item image; image.kind = dk::Kind::image; image.id = "sha256:" + hex; image.refs = {"app:1"};
        check(dk::removal_args(image) == std::vector<std::string>{"image", "rm", "sha256:" + hex}, "Image with one tag removed by ID");
        image.refs = {"app:1", "app:latest"};
        check(dk::removal_args(image) == std::vector<std::string>{"image", "rm", "app:1", "app:latest"}, "Image with several tags removed tag by tag");
        image.refs = {"app:1", "--force"};
        check(dk::removal_args(image).empty(), "Option-like tag refused");
        dk::Item volume; volume.kind = dk::Kind::volume; volume.id = "pgdata";
        check(dk::removal_args(volume) == std::vector<std::string>{"volume", "rm", "pgdata"}, "Volume removed by name without --force");
        volume.id = "x; rm -rf";
        check(dk::removal_args(volume).empty(), "Invalid volume name gives no command");
        dk::Item cache; cache.kind = dk::Kind::build_cache; cache.bytes = 0;
        check(!dk::blocked_reason(cache).empty(), "Empty build cache not selectable");
        cache.bytes = 10;
        check(dk::removal_args(cache) == std::vector<std::string>{"builder", "prune", "--force"}, "Build cache prune removes only unused cache");
        check(dk::removal_order(dk::Kind::container) < dk::removal_order(dk::Kind::image) &&
              dk::removal_order(dk::Kind::image) < dk::removal_order(dk::Kind::volume), "Containers go before the images and volumes they use");
        check(dk::parse_kind("volume") == dk::Kind::volume && !dk::parse_kind("network"), "Kinds parsed");
    }

    std::cout << checks << " cleanup catalog checks; " << failures << " failures.\n";
    return failures ? 1 : 0;
}
