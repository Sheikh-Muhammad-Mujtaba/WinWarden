#pragma once
#include "core/schedule.hpp"

namespace zeroday {

// Reads idle time, power source and full-screen/presentation state for schedule conditions
// (PLAN.md section 13). Read-only; values that cannot be read stay `unknown` so the policy
// never treats them as satisfied.
[[nodiscard]] SystemState readSystemState();

// The computer's local time zone as TimeZoneRules, resolving DST as documented in schedule.hpp.
[[nodiscard]] const TimeZoneRules& systemTimeZone();

} // namespace zeroday
