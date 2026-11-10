// Schedule policy (PLAN.md section 13): next-run computation across DST, weekday lists,
// intervals, disabled schedules, missed runs and run conditions. Synthetic data only.
#include "core/schedule.hpp"

#include <iostream>
#include <string>

using namespace zeroday;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}

constexpr std::int64_t kMinute = 60'000;
constexpr std::int64_t kHour = 60 * kMinute;

std::int64_t utc(int year, int month, int day, int hour = 0, int minute = 0) {
    return (days_from_civil({year, month, day}) * 24 * 60 + hour * 60 + minute) * kMinute;
}

// US Eastern rules for 2026: DST from 2026-03-08 02:00 EST (07:00 UTC) to
// 2026-11-01 02:00 EDT (06:00 UTC). Standard offset -5 h, daylight -4 h.
class EasternZone final : public TimeZoneRules {
public:
    [[nodiscard]] static std::int64_t spring() { return utc(2026, 3, 8, 7, 0); }
    [[nodiscard]] static std::int64_t fall() { return utc(2026, 11, 1, 6, 0); }
    [[nodiscard]] static int offset_minutes_at(std::int64_t instant) {
        return (instant >= spring() && instant < fall()) ? -4 * 60 : -5 * 60;
    }
    LocalTime to_local(std::int64_t instant) const override {
        return FixedOffsetZone(offset_minutes_at(instant)).to_local(instant);
    }
    std::int64_t from_local(CivilDate date, int minute) const override {
        const auto earlier = FixedOffsetZone(-4 * 60).from_local(date, minute);  // daylight reading
        const auto later = FixedOffsetZone(-5 * 60).from_local(date, minute);    // standard reading
        const bool earlier_valid = offset_minutes_at(earlier) == -4 * 60;
        const bool later_valid = offset_minutes_at(later) == -5 * 60;
        if (earlier_valid && later_valid) return earlier < later ? earlier : later;  // fall back: first time
        if (earlier_valid) return earlier;
        if (later_valid) return later;
        return later;  // spring forward gap: offset before the change
    }
};

Schedule daily(int minute) {
    Schedule schedule;
    schedule.id = "s1"; schedule.name = "Nightly"; schedule.profile_id = "quick";
    schedule.cadence = Cadence::daily; schedule.minute_of_day = minute;
    return schedule;
}

Schedule weekly(int mask, int minute) {
    auto schedule = daily(minute);
    schedule.cadence = Cadence::weekly; schedule.weekdays = mask;
    return schedule;
}

constexpr int kMon = 1, kTue = 2, kWed = 4, kThu = 8, kFri = 16, kSat = 32, kSun = 64;
}  // namespace

int main() {
    const FixedOffsetZone utc_zone(0);
    const EasternZone eastern;

    // Calendar arithmetic.
    check(days_from_civil({1970, 1, 1}) == 0, "Epoch day");
    check(weekday_of({1970, 1, 1}) == 3, "1970-01-01 was a Thursday");
    check(weekday_of({2026, 11, 10}) == 1, "2026-11-10 is a Tuesday");
    check(weekday_of({2024, 2, 29}) == 3, "Leap day 2024 was a Thursday");
    for (const auto days : {-800000LL, -1LL, 0LL, 1LL, 19000LL, 20000LL, 60000LL})
        check(days_from_civil(civil_from_days(days)) == days, "Civil date round trip");
    check(civil_from_days(days_from_civil({2028, 2, 29})) == CivilDate{2028, 2, 29}, "Leap day exists in 2028");
    check(civil_from_days(days_from_civil({2026, 12, 31}) + 1) == CivilDate{2027, 1, 1}, "Year rollover");

    // Fixed offset zone.
    {
        const FixedOffsetZone plus(330);  // UTC+05:30
        const auto local = plus.to_local(utc(2026, 11, 10, 20, 0));
        check(local.date == CivilDate{2026, 11, 11} && local.minute_of_day == 90, "Offset zone crosses midnight");
        check(plus.from_local({2026, 11, 11}, 90) == utc(2026, 11, 10, 20, 0), "Offset zone round trip");
        const FixedOffsetZone minus(-300);
        check(minus.to_local(utc(2026, 11, 10, 3, 0)).date == CivilDate{2026, 11, 9}, "Negative offset goes back a day");
    }

    // Daily.
    {
        const auto schedule = daily(9 * 60 + 30);
        check(next_run(schedule, utc(2026, 11, 10, 8, 0), utc_zone) == utc(2026, 11, 10, 9, 30), "Daily later today");
        check(next_run(schedule, utc(2026, 11, 10, 9, 30), utc_zone) == utc(2026, 11, 11, 9, 30), "Daily slot itself is not after itself");
        check(next_run(schedule, utc(2026, 11, 10, 23, 59), utc_zone) == utc(2026, 11, 11, 9, 30), "Daily after the time passed");
        check(next_run(daily(0), utc(2026, 12, 31, 12, 0), utc_zone) == utc(2027, 1, 1, 0, 0), "Daily across the year end");
    }

    // Weekly day lists.
    {
        const auto schedule = weekly(kMon | kThu, 9 * 60);
        check(next_run(schedule, utc(2026, 11, 10, 12, 0), utc_zone) == utc(2026, 11, 12, 9, 0), "Tuesday goes to Thursday");
        check(next_run(schedule, utc(2026, 11, 12, 9, 0), utc_zone) == utc(2026, 11, 16, 9, 0), "Thursday slot goes to Monday");
        check(next_run(schedule, utc(2026, 11, 12, 8, 59), utc_zone) == utc(2026, 11, 12, 9, 0), "Before Thursday slot");
        const auto sunday_only = weekly(kSun, 23 * 60 + 59);
        check(next_run(sunday_only, utc(2026, 11, 15, 23, 59), utc_zone) == utc(2026, 11, 22, 23, 59), "One weekday repeats weekly");
        const auto every_day = weekly(kAllWeekdays, 60);
        check(next_run(every_day, utc(2026, 11, 10, 1, 0), utc_zone) == utc(2026, 11, 11, 1, 0), "All weekdays behaves like daily");
        const auto weekend = weekly(kSat | kSun, 8 * 60);
        check(next_run(weekend, utc(2026, 11, 10, 0, 0), utc_zone) == utc(2026, 11, 14, 8, 0), "Weekend list skips the work week");
        const auto empty = weekly(0, 60);
        check(!next_run(empty, 0, utc_zone), "Weekly with no day has no next run");
        check(!validate_schedule(empty).ok, "Weekly with no day is invalid");
    }

    // Weekday follows local time, not UTC.
    {
        const FixedOffsetZone plus(10 * 60);  // UTC+10: Wednesday 02:00 local is Tuesday 16:00 UTC
        const auto schedule = weekly(kWed, 2 * 60);
        check(next_run(schedule, utc(2026, 11, 10, 0, 0), plus) == utc(2026, 11, 10, 16, 0), "Weekday uses local calendar");
    }

    // Intervals.
    {
        auto schedule = daily(0);
        schedule.cadence = Cadence::interval; schedule.interval_minutes = 90;
        check(next_run(schedule, utc(2026, 11, 10, 10, 0), utc_zone) == utc(2026, 11, 10, 11, 30), "Interval adds minutes");
        schedule.interval_minutes = 14;
        check(!validate_schedule(schedule).ok, "Interval under 15 minutes is refused");
        schedule.interval_minutes = kMaxIntervalMinutes + 1;
        check(!validate_schedule(schedule).ok, "Interval over 7 days is refused");
        schedule.interval_minutes = kMaxIntervalMinutes;
        check(validate_schedule(schedule).ok, "7 days is allowed");
    }

    // Disabled and invalid schedules never run.
    {
        auto schedule = daily(60);
        schedule.enabled = false;
        check(!next_run(schedule, 0, utc_zone), "Disabled schedule has no next run");
        const auto decision = decide_schedule(schedule, utc(2030, 1, 1), utc_zone, SystemState{});
        check(decision.action == ScheduleAction::wait, "Disabled schedule is never decided to run");
        schedule.enabled = true; schedule.minute_of_day = 24 * 60;
        check(!validate_schedule(schedule).ok && !next_run(schedule, 0, utc_zone), "Out-of-range minute is invalid");
        schedule.minute_of_day = 60; schedule.name = "   ";
        check(!validate_schedule(schedule).ok, "Blank name is invalid");
        schedule.name = std::string(61, 'x');
        check(!validate_schedule(schedule).ok, "Long name is invalid");
        schedule.name = "bad\nname";
        check(!validate_schedule(schedule).ok, "Control characters are invalid");
        schedule.name = "ok"; schedule.profile_id.clear();
        check(!validate_schedule(schedule).ok, "A profile is required");
    }

    // Daylight saving time (US Eastern, 2026).
    {
        check(EasternZone::offset_minutes_at(utc(2026, 3, 8, 6, 59)) == -300 && EasternZone::offset_minutes_at(utc(2026, 3, 8, 7, 0)) == -240,
              "Fake zone switches at the spring transition");
        // 02:30 does not exist on 2026-03-08; the run lands at 03:30 EDT (07:30 UTC), once.
        const auto schedule = daily(2 * 60 + 30);
        const auto after_saturday = utc(2026, 3, 7, 0, 0);
        const auto spring_slot = next_run(schedule, after_saturday, eastern);
        check(spring_slot == utc(2026, 3, 7, 7, 30), "Saturday 02:30 EST is 07:30 UTC");
        const auto skipped_day = next_run(schedule, *spring_slot, eastern);
        check(skipped_day == utc(2026, 3, 8, 7, 30), "Nonexistent 02:30 runs after the gap, at 03:30 EDT");
        const auto monday = next_run(schedule, *skipped_day, eastern);
        check(monday == utc(2026, 3, 9, 6, 30), "Next day returns to 02:30 EDT");
        // 01:30 happens twice on 2026-11-01; it runs once, at the first occurrence.
        const auto fall_schedule = daily(1 * 60 + 30);
        const auto first = next_run(fall_schedule, utc(2026, 10, 31, 12, 0), eastern);
        check(first == utc(2026, 11, 1, 5, 30), "Repeated 01:30 uses the first occurrence (EDT)");
        const auto second = next_run(fall_schedule, *first, eastern);
        check(second == utc(2026, 11, 2, 6, 30), "The second 01:30 (EST) does not run again");
        // A normal day keeps wall-clock time across the change.
        const auto noon = daily(12 * 60);
        check(next_run(noon, utc(2026, 11, 1, 18, 0), eastern) == utc(2026, 11, 2, 17, 0), "Noon after fall back is 17:00 UTC");
        check(next_run(noon, utc(2026, 3, 8, 17, 0), eastern) == utc(2026, 3, 9, 16, 0), "Noon after spring forward is 16:00 UTC");
        // Weekly crossing the spring change: Sunday 2026-03-08 03:00 is a valid weekly slot.
        const auto sunday = weekly(kSun, 3 * 60);
        check(next_run(sunday, utc(2026, 3, 7, 0, 0), eastern) == utc(2026, 3, 8, 7, 0), "Weekly slot right at the transition");
        // The anchor protects against double runs: a handled gap slot is not repeated.
        auto handled = daily(2 * 60 + 30);
        handled.anchor_ms = utc(2026, 3, 8, 7, 30);
        check(next_run(handled, handled.anchor_ms, eastern) == utc(2026, 3, 9, 6, 30), "Handled slot is not repeated");
    }

    // Conditions: asked-for conditions that cannot be read are not met.
    {
        ScheduleConditions none;
        none.skip_when_fullscreen = false;
        check(check_conditions(none, SystemState{}).met, "No conditions are always met");
        ScheduleConditions idle;
        idle.only_when_idle = true; idle.skip_when_fullscreen = false;
        check(!check_conditions(idle, SystemState{}).met, "Unreadable idle time is not assumed idle");
        check(!check_conditions(idle, {kIdleSecondsRequired - 1, Tri::yes, Tri::no}).met, "Not idle long enough");
        check(check_conditions(idle, {kIdleSecondsRequired, Tri::no, Tri::yes}).met, "Idle long enough; other states ignored");
        ScheduleConditions ac;
        ac.only_on_ac_power = true; ac.skip_when_fullscreen = false;
        check(!check_conditions(ac, {0, Tri::no, Tri::no}).met, "On battery blocks");
        check(!check_conditions(ac, {0, Tri::unknown, Tri::no}).met, "Unknown power source blocks");
        check(check_conditions(ac, {0, Tri::yes, Tri::no}).met, "AC power passes");
        ScheduleConditions full;
        full.skip_when_fullscreen = true;
        check(!check_conditions(full, {0, Tri::yes, Tri::yes}).met, "Full-screen app blocks");
        check(!check_conditions(full, {0, Tri::yes, Tri::unknown}).met, "Unknown full-screen state blocks");
        check(check_conditions(full, {0, Tri::yes, Tri::no}).met, "No full-screen app passes");
        check(!check_conditions(full, {0, Tri::yes, Tri::yes}).reason.empty(), "Blocked result explains why");
    }

    // Deciding: waiting, running, deferring and missed runs.
    {
        auto schedule = daily(9 * 60);
        schedule.anchor_ms = utc(2026, 11, 9, 12, 0);
        const SystemState ready{kIdleSecondsRequired, Tri::yes, Tri::no};
        const auto due = utc(2026, 11, 10, 9, 0);
        check(decide_schedule(schedule, due - kMinute, utc_zone, ready).action == ScheduleAction::wait, "Before the slot: wait");
        check(decide_schedule(schedule, due, utc_zone, ready).action == ScheduleAction::run, "At the slot: run");
        check(decide_schedule(schedule, due, utc_zone, ready).due_ms == due, "Decision names the slot");
        check(decide_schedule(schedule, due + kHour, utc_zone, ready).action == ScheduleAction::run, "Inside the window: still run");

        auto picky = schedule;
        picky.conditions.only_on_ac_power = true;
        const SystemState battery{kIdleSecondsRequired, Tri::no, Tri::no};
        const auto deferred = decide_schedule(picky, due + 5 * kMinute, utc_zone, battery);
        check(deferred.action == ScheduleAction::defer && !deferred.reason.empty(), "Unmet condition defers with a reason");
        check(decide_schedule(picky, due + 6 * kMinute, utc_zone, ready).action == ScheduleAction::run, "Deferred run starts once conditions pass");

        // Missed: past the window, policy decides.
        const auto late_now = due + kDeferralWindowMs + kMinute;
        auto skip = schedule;
        skip.conditions.missed = MissedPolicy::skip;
        const auto skipped = decide_schedule(skip, late_now, utc_zone, ready);
        check(skipped.action == ScheduleAction::skip_missed && skipped.late, "Missed slot is skipped under the skip policy");
        auto catch_up = schedule;
        catch_up.conditions.missed = MissedPolicy::run_when_possible;
        const auto caught = decide_schedule(catch_up, late_now, utc_zone, ready);
        check(caught.action == ScheduleAction::run && caught.late, "Missed slot runs under run-when-possible");
        catch_up.conditions.only_on_ac_power = true;
        check(decide_schedule(catch_up, late_now, utc_zone, battery).action == ScheduleAction::defer, "Catch-up run still honours conditions");
        check(decide_schedule(skip, due + kDeferralWindowMs, utc_zone, ready).action == ScheduleAction::run, "Exactly at the window edge is not yet missed");

        // After the missed slot is handled (anchor moved to now) the next slot is the future one.
        skip.anchor_ms = late_now;
        const auto next = next_run(skip, skip.anchor_ms, utc_zone);
        check(next == utc(2026, 11, 11, 9, 0), "After skipping, the next slot is the following day");
        check(decide_schedule(skip, late_now + kMinute, utc_zone, ready).action == ScheduleAction::wait, "Skipped slot does not fire again");

        // Several missed days produce one decision, not a backlog.
        auto week_off = schedule;
        week_off.anchor_ms = utc(2026, 11, 1, 12, 0);
        check(decide_schedule(week_off, utc(2026, 11, 10, 10, 0), utc_zone, ready).action == ScheduleAction::run, "Many missed days still decide one run");
        week_off.anchor_ms = utc(2026, 11, 10, 10, 0);
        check(decide_schedule(week_off, utc(2026, 11, 10, 10, 1), utc_zone, ready).action == ScheduleAction::wait, "Once handled, no backlog remains");

        // Interval schedule counts from the anchor.
        auto interval = daily(0);
        interval.cadence = Cadence::interval; interval.interval_minutes = 60; interval.anchor_ms = utc(2026, 11, 10, 8, 0);
        check(decide_schedule(interval, utc(2026, 11, 10, 8, 59), utc_zone, ready).action == ScheduleAction::wait, "Interval waits");
        check(decide_schedule(interval, utc(2026, 11, 10, 9, 0), utc_zone, ready).action == ScheduleAction::run, "Interval runs after its length");
    }

    // Names, descriptions and the read-only guarantee.
    {
        check(describe_cadence(daily(150)) == "Every day at 02:30", "Daily description");
        check(describe_cadence(weekly(kMon | kThu, 9 * 60)) == "Mon, Thu at 09:00", "Weekly description");
        auto interval = daily(0);
        interval.cadence = Cadence::interval;
        interval.interval_minutes = 360;
        check(describe_cadence(interval) == "Every 6 hours", "Interval hours description");
        interval.interval_minutes = 1440;
        check(describe_cadence(interval) == "Every 1 day", "Interval day description");
        interval.interval_minutes = 45;
        check(describe_cadence(interval) == "Every 45 minutes", "Interval minutes description");
        for (const auto cadence : {Cadence::daily, Cadence::weekly, Cadence::interval})
            check(parse_cadence(cadence_name(cadence)) == cadence, "Cadence name round trip");
        for (const auto policy : {MissedPolicy::run_when_possible, MissedPolicy::skip})
            check(parse_missed_policy(missed_policy_name(policy)) == policy, "Missed policy name round trip");
        check(!parse_cadence("monthly") && !parse_missed_policy("later"), "Unknown names are refused");
        check(profile_checks_schedulable({"registry", "browser", "host", "filesystem", "patterns", "network"}), "Every current check only reads");
        check(!profile_checks_schedulable({"registry", "quarantine"}), "Unknown (possibly mutating) checks cannot be scheduled");
        check(!profile_checks_schedulable({}), "An empty profile cannot be scheduled");
    }

    std::cout << checks << " schedule policy checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
