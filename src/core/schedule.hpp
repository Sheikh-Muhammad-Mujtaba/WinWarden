#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zeroday {

// Portable schedule policy (PLAN.md section 13). No Qt, no clock, no OS calls: the caller
// supplies the time zone rules and a snapshot of the system state. Schedules only name a
// scan profile; they can never describe a removal, quarantine or repair.

struct CivilDate {
    int year{1970};
    int month{1};
    int day{1};
    friend bool operator==(const CivilDate&, const CivilDate&) = default;
};

[[nodiscard]] std::int64_t days_from_civil(CivilDate date);  // days since 1970-01-01
[[nodiscard]] CivilDate civil_from_days(std::int64_t days);
[[nodiscard]] int weekday_of(CivilDate date);  // 0 = Monday ... 6 = Sunday

struct LocalTime {
    CivilDate date;
    int minute_of_day{0};  // 0..1439
};

// Local time zone behaviour. Implementations must resolve DST like this:
// - a local time that does not exist (spring forward) maps to the same wall-clock reading
//   using the offset before the change, so it lands after the gap;
// - a local time that happens twice (fall back) maps to the earlier instant.
class TimeZoneRules {
public:
    virtual ~TimeZoneRules() = default;
    [[nodiscard]] virtual LocalTime to_local(std::int64_t utc_ms) const = 0;
    [[nodiscard]] virtual std::int64_t from_local(CivilDate date, int minute_of_day) const = 0;
};

// Fixed UTC offset, used as a fallback and in tests.
class FixedOffsetZone final : public TimeZoneRules {
public:
    explicit FixedOffsetZone(int offset_minutes = 0) : offset_minutes_(offset_minutes) {}
    [[nodiscard]] LocalTime to_local(std::int64_t utc_ms) const override;
    [[nodiscard]] std::int64_t from_local(CivilDate date, int minute_of_day) const override;

private:
    int offset_minutes_;
};

enum class Cadence { daily, weekly, interval };
enum class MissedPolicy { run_when_possible, skip };

[[nodiscard]] std::string_view cadence_name(Cadence cadence);
[[nodiscard]] std::optional<Cadence> parse_cadence(std::string_view name);
[[nodiscard]] std::string_view missed_policy_name(MissedPolicy policy);
[[nodiscard]] std::optional<MissedPolicy> parse_missed_policy(std::string_view name);

constexpr int kMinIntervalMinutes = 15;
constexpr int kMaxIntervalMinutes = 7 * 24 * 60;
constexpr int kMaxScheduleNameLength = 60;
constexpr int kAllWeekdays = 0x7F;  // bit 0 = Monday ... bit 6 = Sunday

// A due slot stays valid this long. Inside the window an unmet condition only delays the
// run; after it the slot counts as missed and the missed-run policy applies.
constexpr std::int64_t kDeferralWindowMs = 2LL * 60 * 60 * 1000;
// The computer counts as idle after this long without keyboard or mouse input.
constexpr int kIdleSecondsRequired = 5 * 60;

struct ScheduleConditions {
    bool only_when_idle{false};
    bool only_on_ac_power{false};
    bool skip_when_fullscreen{true};
    MissedPolicy missed{MissedPolicy::run_when_possible};
};

struct Schedule {
    std::string id;
    std::string name;
    std::string profile_id;
    std::string target;  // local folder for profiles that scan files; may be empty
    Cadence cadence{Cadence::daily};
    int weekdays{kAllWeekdays};    // used by weekly
    int minute_of_day{2 * 60};     // used by daily and weekly, local time
    int interval_minutes{6 * 60};  // used by interval
    bool enabled{true};
    ScheduleConditions conditions;
    // Last instant this schedule was handled (created, started, or skipped). The next slot
    // is always computed after it, so a handled slot is never run twice.
    std::int64_t anchor_ms{0};
};

struct ScheduleValidation {
    bool ok{false};
    std::string error;
};

[[nodiscard]] ScheduleValidation validate_schedule(const Schedule& schedule);

// First slot strictly after `after_ms`, or nothing when the schedule is disabled or invalid.
[[nodiscard]] std::optional<std::int64_t> next_run(const Schedule& schedule, std::int64_t after_ms,
                                                   const TimeZoneRules& zone);

enum class Tri { unknown, no, yes };

struct SystemState {
    int idle_seconds{-1};  // negative: could not be read
    Tri on_ac_power{Tri::unknown};
    Tri fullscreen_or_presenting{Tri::unknown};
};

struct ConditionResult {
    bool met{true};
    std::string reason;  // empty when met
};

// A condition the user asked for that cannot be read counts as not met: it is never
// assumed to be fine.
[[nodiscard]] ConditionResult check_conditions(const ScheduleConditions& conditions, const SystemState& state);

enum class ScheduleAction {
    wait,         // nothing is due yet, or the schedule is disabled
    run,          // start the profile now
    defer,        // due, but a condition is not met; try again later
    skip_missed,  // the slot expired and the policy says to skip it
};

struct ScheduleDecision {
    ScheduleAction action{ScheduleAction::wait};
    std::int64_t due_ms{0};  // the slot being decided; 0 when none
    bool late{false};        // past the slot's validity window
    std::string reason;
};

[[nodiscard]] ScheduleDecision decide_schedule(const Schedule& schedule, std::int64_t now_ms,
                                               const TimeZoneRules& zone, const SystemState& state);

// Short human text such as "Every day at 02:30" or "Mon, Thu at 09:00".
[[nodiscard]] std::string describe_cadence(const Schedule& schedule);

// Schedules may start only checks that read. Every CheckKind of scan_profiles.hpp does today;
// the test pins that list so a future mutating check cannot be scheduled by accident.
[[nodiscard]] bool profile_checks_schedulable(const std::vector<std::string>& check_names);

} // namespace zeroday
