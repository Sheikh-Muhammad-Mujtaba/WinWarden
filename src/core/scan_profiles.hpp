#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zeroday {

// Read-only checks the job runner can start. Order is the run order within a batch:
// quick artifact checks first, then file-system inventory, then patterns, then network.
enum class CheckKind { registry, browser, host, filesystem, patterns, network };

[[nodiscard]] std::string_view check_name(CheckKind kind);
[[nodiscard]] std::optional<CheckKind> parse_check(std::string_view name);
// True when the check needs a folder or drive target.
[[nodiscard]] bool check_needs_target(CheckKind kind);

struct ScanProfile {
    std::string id;
    std::string name;
    std::string description;
    std::vector<CheckKind> checks;
    bool all_fixed_drives{false};  // Deep scan: run target checks on every ready fixed drive
    bool built_in{true};
};

[[nodiscard]] const std::vector<ScanProfile>& built_in_profiles();

struct ProfileValidation {
    bool ok{false};
    std::string error;
    std::vector<CheckKind> checks;  // de-duplicated, in run order
};

// Validates user-supplied names and check ids for a custom profile.
[[nodiscard]] ProfileValidation validate_profile(std::string_view name, const std::vector<std::string>& checks);

struct PlannedJob {
    CheckKind kind{CheckKind::registry};
    std::string target;  // empty for checks without a target
    std::string skip_reason;  // non-empty: recorded as skipped, never run
};

struct PlanInputs {
    std::vector<CheckKind> checks;
    std::vector<std::string> targets;  // chosen folder/drive, or every ready fixed drive
    bool patterns_available{false};
};

// Expands checks x targets into an ordered job list. Missing targets and
// unavailable engines become explicit skipped jobs rather than silent omissions.
[[nodiscard]] std::vector<PlannedJob> plan_jobs(const PlanInputs& inputs);

} // namespace zeroday
