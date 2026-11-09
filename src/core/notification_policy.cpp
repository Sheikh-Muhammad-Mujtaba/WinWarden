#include "core/notification_policy.hpp"

#include <utility>

namespace zeroday {
namespace {
constexpr std::array<std::pair<NoticeKind, std::string_view>, kNoticeKindCount> kKinds{{
    {NoticeKind::scan_finished, "scan_finished"},
    {NoticeKind::findings, "findings"},
    {NoticeKind::known_malicious, "known_malicious"},
    {NoticeKind::check_failed, "check_failed"},
    {NoticeKind::action_finished, "action_finished"},
}};
constexpr int kMinutesPerDay = 24 * 60;
} // namespace

std::string_view notice_kind_name(NoticeKind kind) {
    for (const auto& [value, name] : kKinds)
        if (value == kind) return name;
    return {};
}

std::optional<NoticeKind> parse_notice_kind(std::string_view name) {
    for (const auto& [value, text] : kKinds)
        if (text == name) return value;
    return std::nullopt;
}

std::string_view notice_severity_name(NoticeSeverity severity) {
    switch (severity) {
    case NoticeSeverity::info: return "info";
    case NoticeSeverity::warning: return "warning";
    case NoticeSeverity::high: return "high";
    }
    return "info";
}

bool in_quiet_hours(int minute, int start, int end) {
    minute = ((minute % kMinutesPerDay) + kMinutesPerDay) % kMinutesPerDay;
    if (start == end) return false;
    return start < end ? (minute >= start && minute < end) : (minute >= start || minute < end);
}

PopupDecision decide_popup(NoticeKind kind, NoticeSeverity severity, const NoticePreferences& prefs,
                           int minute_of_day, std::int64_t ms_since_last_popup) {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= prefs.popups.size() || !prefs.popups[index]) return {false, "pop-ups for this event are off"};
    if (static_cast<int>(severity) < static_cast<int>(prefs.minimum)) return {false, "below the minimum severity"};
    if (prefs.quiet_hours && in_quiet_hours(minute_of_day, prefs.quiet_start_minute, prefs.quiet_end_minute))
        return {false, "quiet hours"};
    if (ms_since_last_popup >= 0 && ms_since_last_popup < kMinPopupGapMs) return {false, "folded into the bell"};
    return {true, {}};
}

} // namespace zeroday
