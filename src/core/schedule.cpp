#include "core/schedule.hpp"

#include "core/scan_profiles.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace zeroday {
namespace {

constexpr std::int64_t kMsPerMinute = 60'000;
constexpr std::int64_t kMsPerDay = 24LL * 60 * kMsPerMinute;
constexpr int kMinutesPerDay = 24 * 60;
constexpr int kLookaheadDays = 9;  // covers a weekly schedule plus a DST shift

constexpr std::array<std::pair<Cadence, std::string_view>, 3> kCadences{{
    {Cadence::daily, "daily"}, {Cadence::weekly, "weekly"}, {Cadence::interval, "interval"}}};
constexpr std::array<std::pair<MissedPolicy, std::string_view>, 2> kPolicies{{
    {MissedPolicy::run_when_possible, "run"}, {MissedPolicy::skip, "skip"}}};

bool printable(std::string_view text) {
    return std::none_of(text.begin(), text.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return byte < 0x20 || byte == 0x7F;
    });
}

std::int64_t floor_div(std::int64_t value, std::int64_t divisor) {
    auto quotient = value / divisor;
    if ((value % divisor != 0) && ((value < 0) != (divisor < 0))) --quotient;
    return quotient;
}

} // namespace

std::int64_t days_from_civil(CivilDate date) {
    // Howard Hinnant's algorithm, proleptic Gregorian calendar.
    std::int64_t y = date.year;
    const unsigned m = static_cast<unsigned>(date.month);
    const unsigned d = static_cast<unsigned>(date.day);
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const auto yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

CivilDate civil_from_days(std::int64_t days) {
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const auto doe = static_cast<unsigned>(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return {static_cast<int>(y + (m <= 2 ? 1 : 0)), static_cast<int>(m), static_cast<int>(d)};
}

int weekday_of(CivilDate date) {
    // 1970-01-01 was a Thursday (index 3 with Monday = 0).
    const auto days = days_from_civil(date);
    return static_cast<int>(((days % 7) + 7 + 3) % 7);
}

LocalTime FixedOffsetZone::to_local(std::int64_t utc_ms) const {
    const auto local_ms = utc_ms + static_cast<std::int64_t>(offset_minutes_) * kMsPerMinute;
    const auto days = floor_div(local_ms, kMsPerDay);
    const auto minute = static_cast<int>((local_ms - days * kMsPerDay) / kMsPerMinute);
    return {civil_from_days(days), minute};
}

std::int64_t FixedOffsetZone::from_local(CivilDate date, int minute_of_day) const {
    return (days_from_civil(date) * kMinutesPerDay + minute_of_day - offset_minutes_) * kMsPerMinute;
}

std::string_view cadence_name(Cadence cadence) {
    for (const auto& [value, name] : kCadences)
        if (value == cadence) return name;
    return {};
}

std::optional<Cadence> parse_cadence(std::string_view name) {
    for (const auto& [value, text] : kCadences)
        if (text == name) return value;
    return std::nullopt;
}

std::string_view missed_policy_name(MissedPolicy policy) {
    for (const auto& [value, name] : kPolicies)
        if (value == policy) return name;
    return {};
}

std::optional<MissedPolicy> parse_missed_policy(std::string_view name) {
    for (const auto& [value, text] : kPolicies)
        if (text == name) return value;
    return std::nullopt;
}

ScheduleValidation validate_schedule(const Schedule& schedule) {
    ScheduleValidation result;
    if (schedule.name.find_first_not_of(' ') == std::string::npos) { result.error = "Name the schedule"; return result; }
    if (schedule.name.size() > static_cast<std::size_t>(kMaxScheduleNameLength)) {
        result.error = "Schedule name is longer than 60 characters";
        return result;
    }
    if (!printable(schedule.name) || !printable(schedule.target)) {
        result.error = "Text contains control characters";
        return result;
    }
    if (schedule.profile_id.empty()) { result.error = "Choose a scan profile"; return result; }
    if (schedule.minute_of_day < 0 || schedule.minute_of_day >= kMinutesPerDay) {
        result.error = "Time of day is out of range";
        return result;
    }
    if (schedule.cadence == Cadence::weekly && (schedule.weekdays & kAllWeekdays) == 0) {
        result.error = "Choose at least one weekday";
        return result;
    }
    if (schedule.cadence == Cadence::interval &&
        (schedule.interval_minutes < kMinIntervalMinutes || schedule.interval_minutes > kMaxIntervalMinutes)) {
        result.error = "Interval must be between 15 minutes and 7 days";
        return result;
    }
    result.ok = true;
    return result;
}

std::optional<std::int64_t> next_run(const Schedule& schedule, std::int64_t after_ms, const TimeZoneRules& zone) {
    if (!schedule.enabled || !validate_schedule(schedule).ok) return std::nullopt;
    if (schedule.cadence == Cadence::interval)
        return after_ms + static_cast<std::int64_t>(schedule.interval_minutes) * kMsPerMinute;
    const auto start_day = days_from_civil(zone.to_local(after_ms).date);
    // Start one day back: an offset change can place yesterday's slot after `after_ms`.
    for (int offset = -1; offset <= kLookaheadDays; ++offset) {
        const auto date = civil_from_days(start_day + offset);
        if (schedule.cadence == Cadence::weekly && ((schedule.weekdays >> weekday_of(date)) & 1) == 0) continue;
        const auto instant = zone.from_local(date, schedule.minute_of_day);
        if (instant > after_ms) return instant;
    }
    return std::nullopt;
}

ConditionResult check_conditions(const ScheduleConditions& conditions, const SystemState& state) {
    if (conditions.only_when_idle) {
        if (state.idle_seconds < 0) return {false, "Waiting: could not read whether the computer is idle"};
        if (state.idle_seconds < kIdleSecondsRequired) return {false, "Waiting for the computer to be idle"};
    }
    if (conditions.only_on_ac_power) {
        if (state.on_ac_power == Tri::unknown) return {false, "Waiting: could not read the power source"};
        if (state.on_ac_power == Tri::no) return {false, "Waiting for AC power"};
    }
    if (conditions.skip_when_fullscreen) {
        if (state.fullscreen_or_presenting == Tri::unknown)
            return {false, "Waiting: could not read whether a full-screen app is active"};
        if (state.fullscreen_or_presenting == Tri::yes)
            return {false, "Waiting: a full-screen app or presentation is active"};
    }
    return {true, {}};
}

ScheduleDecision decide_schedule(const Schedule& schedule, std::int64_t now_ms, const TimeZoneRules& zone,
                                 const SystemState& state) {
    ScheduleDecision decision;
    if (!schedule.enabled) { decision.reason = "Disabled"; return decision; }
    const auto due = next_run(schedule, schedule.anchor_ms, zone);
    if (!due) { decision.reason = "No next run"; return decision; }
    decision.due_ms = *due;
    if (now_ms < *due) return decision;
    const bool expired = now_ms - *due > kDeferralWindowMs;
    decision.late = expired;
    if (expired && schedule.conditions.missed == MissedPolicy::skip) {
        decision.action = ScheduleAction::skip_missed;
        decision.reason = "Missed run skipped: the app or computer was not ready within 2 hours of the scheduled time";
        return decision;
    }
    const auto conditions = check_conditions(schedule.conditions, state);
    if (conditions.met) {
        decision.action = ScheduleAction::run;
        return decision;
    }
    decision.action = ScheduleAction::defer;
    decision.reason = conditions.reason;
    return decision;
}

std::string describe_cadence(const Schedule& schedule) {
    char time[16];
    std::snprintf(time, sizeof time, "%02d:%02d", schedule.minute_of_day / 60, schedule.minute_of_day % 60);
    if (schedule.cadence == Cadence::daily) return std::string("Every day at ") + time;
    if (schedule.cadence == Cadence::interval) {
        const int m = schedule.interval_minutes;
        if (m % kMinutesPerDay == 0)
            return "Every " + std::to_string(m / kMinutesPerDay) + (m == kMinutesPerDay ? " day" : " days");
        if (m % 60 == 0) return "Every " + std::to_string(m / 60) + (m == 60 ? " hour" : " hours");
        return "Every " + std::to_string(m) + " minutes";
    }
    static constexpr std::array<const char*, 7> names{"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    std::string days;
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (((schedule.weekdays >> index) & 1) == 0) continue;
        if (!days.empty()) days += ", ";
        days += names[index];
    }
    return days + " at " + time;
}

bool profile_checks_schedulable(const std::vector<std::string>& check_names) {
    if (check_names.empty()) return false;
    return std::all_of(check_names.begin(), check_names.end(), [](const std::string& name) {
        const auto kind = parse_check(name);
        if (!kind) return false;
        switch (*kind) {
        case CheckKind::registry:
        case CheckKind::browser:
        case CheckKind::host:
        case CheckKind::filesystem:
        case CheckKind::patterns:
        case CheckKind::network:
            return true;
        }
        return false;
    });
}

} // namespace zeroday
