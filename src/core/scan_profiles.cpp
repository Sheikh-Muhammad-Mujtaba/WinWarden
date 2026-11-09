#include "core/scan_profiles.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace zeroday {
namespace {

constexpr std::array<std::pair<CheckKind, std::string_view>, 6> kNames{{
    {CheckKind::registry, "registry"},
    {CheckKind::browser, "browser"},
    {CheckKind::host, "host"},
    {CheckKind::filesystem, "filesystem"},
    {CheckKind::patterns, "patterns"},
    {CheckKind::network, "network"},
}};
constexpr std::size_t kMaxProfileName = 60;

std::vector<CheckKind> ordered_unique(std::vector<CheckKind> checks) {
    std::sort(checks.begin(), checks.end());
    checks.erase(std::unique(checks.begin(), checks.end()), checks.end());
    return checks;
}

bool printable(std::string_view text) {
    return std::none_of(text.begin(), text.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return byte < 0x20 || byte == 0x7F;
    });
}

} // namespace

std::string_view check_name(CheckKind kind) {
    for (const auto& [value, name] : kNames)
        if (value == kind) return name;
    return {};
}

std::optional<CheckKind> parse_check(std::string_view name) {
    for (const auto& [value, text] : kNames)
        if (text == name) return value;
    return std::nullopt;
}

bool check_needs_target(CheckKind kind) {
    return kind == CheckKind::filesystem || kind == CheckKind::patterns;
}

const std::vector<ScanProfile>& built_in_profiles() {
    static const std::vector<ScanProfile> profiles{
        {"quick", "Quick scan", "Registry persistence, browser artifacts and running software against offline indicators.",
         {CheckKind::registry, CheckKind::browser, CheckKind::host}, false, true},
        {"filesystem", "File system scan", "Inventory, SHA-256 and indicator matching for the chosen folder or drive.",
         {CheckKind::filesystem}, false, true},
        {"deep", "Deep scan", "Quick scan, then file system inventory and optional patterns on every ready fixed drive.",
         {CheckKind::registry, CheckKind::browser, CheckKind::host, CheckKind::filesystem, CheckKind::patterns}, true, true},
        {"network", "Network scan", "Snapshot of local connections and listeners with process correlation and IOC matching.",
         {CheckKind::network}, false, true},
    };
    return profiles;
}

ProfileValidation validate_profile(std::string_view name, const std::vector<std::string>& checks) {
    ProfileValidation result;
    const auto first = name.find_first_not_of(' ');
    if (first == std::string_view::npos) { result.error = "Name the profile"; return result; }
    if (name.size() > kMaxProfileName) { result.error = "Profile name is longer than 60 characters"; return result; }
    if (!printable(name)) { result.error = "Profile name contains control characters"; return result; }
    if (checks.empty()) { result.error = "Choose at least one check"; return result; }
    std::vector<CheckKind> parsed;
    for (const auto& check : checks) {
        const auto kind = parse_check(check);
        if (!kind) { result.error = "Unknown check: " + check; return result; }
        parsed.push_back(*kind);
    }
    result.checks = ordered_unique(std::move(parsed));
    result.ok = true;
    return result;
}

std::vector<PlannedJob> plan_jobs(const PlanInputs& inputs) {
    std::vector<PlannedJob> jobs;
    for (const auto kind : ordered_unique(inputs.checks)) {
        if (!check_needs_target(kind)) { jobs.push_back({kind, {}, {}}); continue; }
        if (inputs.targets.empty()) {
            jobs.push_back({kind, {}, "No folder or drive was chosen"});
            continue;
        }
        for (const auto& target : inputs.targets) {
            if (kind == CheckKind::patterns && !inputs.patterns_available)
                jobs.push_back({kind, target, "Optional pattern engine is not installed in this build"});
            else
                jobs.push_back({kind, target, {}});
        }
    }
    return jobs;
}

} // namespace zeroday
