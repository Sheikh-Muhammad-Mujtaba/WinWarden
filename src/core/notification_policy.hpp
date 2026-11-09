#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace zeroday {

// Kinds of events the app reports (PLAN.md §13). Every event is kept in the
// in-app notification center; this policy only decides about Windows pop-ups.
enum class NoticeKind { scan_finished, findings, known_malicious, check_failed, action_finished };
enum class NoticeSeverity { info, warning, high };
constexpr std::size_t kNoticeKindCount = 5;

[[nodiscard]] std::string_view notice_kind_name(NoticeKind kind);
[[nodiscard]] std::optional<NoticeKind> parse_notice_kind(std::string_view name);
[[nodiscard]] std::string_view notice_severity_name(NoticeSeverity severity);

struct NoticePreferences {
    std::array<bool, kNoticeKindCount> popups{true, true, true, true, true};
    NoticeSeverity minimum{NoticeSeverity::info};
    bool quiet_hours{false};
    int quiet_start_minute{22 * 60};  // minutes after midnight, local time
    int quiet_end_minute{7 * 60};
};

struct PopupDecision {
    bool show{false};
    std::string reason;  // why a pop-up was not shown (for logs and tests)
};

// Pop-ups closer together than this are folded into the bell instead.
constexpr std::int64_t kMinPopupGapMs = 10'000;

// `minute_of_day` is local time; `ms_since_last_popup` is negative when none was shown yet.
[[nodiscard]] PopupDecision decide_popup(NoticeKind kind, NoticeSeverity severity, const NoticePreferences& prefs,
                                         int minute_of_day, std::int64_t ms_since_last_popup);

// True when `minute` falls in [start, end), wrapping past midnight.
[[nodiscard]] bool in_quiet_hours(int minute, int start, int end);

} // namespace zeroday
