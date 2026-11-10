#include "platform/system_state.hpp"

#include <QDate>
#include <QDateTime>
#include <QTime>
#include <QTimeZone>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#endif

namespace zeroday {
namespace {

class QtLocalZone final : public TimeZoneRules {
public:
    [[nodiscard]] LocalTime to_local(std::int64_t utc_ms) const override {
        const auto local = QDateTime::fromMSecsSinceEpoch(utc_ms, QTimeZone::systemTimeZone());
        const auto date = local.date();
        return {{date.year(), date.month(), date.day()}, local.time().hour() * 60 + local.time().minute()};
    }
    [[nodiscard]] std::int64_t from_local(CivilDate date, int minute_of_day) const override {
        const QDate day(date.year, date.month, date.day);
        const QTime time(minute_of_day / 60, minute_of_day % 60);
        // PreferBefore: a repeated time uses its first occurrence; a skipped time uses the
        // offset before the change, which lands after the gap.
        const QDateTime local(day, time, QTimeZone::systemTimeZone(), QDateTime::TransitionResolution::PreferBefore);
        return local.isValid() ? local.toMSecsSinceEpoch()
                               : QDateTime(day, time, QTimeZone::UTC).toMSecsSinceEpoch();
    }
};

} // namespace

const TimeZoneRules& systemTimeZone() {
    static const QtLocalZone zone;
    return zone;
}

SystemState readSystemState() {
    SystemState state;
#ifdef Q_OS_WIN
    LASTINPUTINFO input{sizeof(LASTINPUTINFO), 0};
    if (GetLastInputInfo(&input)) {
        // Both values are 32-bit tick counts that wrap together; the unsigned difference is correct.
        const DWORD idle_ms = static_cast<DWORD>(GetTickCount()) - input.dwTime;
        state.idle_seconds = static_cast<int>(idle_ms / 1000);
    }
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power)) {
        if (power.ACLineStatus == 1) state.on_ac_power = Tri::yes;
        else if (power.ACLineStatus == 0) state.on_ac_power = Tri::no;
    }
    QUERY_USER_NOTIFICATION_STATE notification{};
    if (SUCCEEDED(SHQueryUserNotificationState(&notification))) {
        const bool blocking = notification == QUNS_BUSY || notification == QUNS_RUNNING_D3D_FULL_SCREEN ||
                              notification == QUNS_PRESENTATION_MODE;
        state.fullscreen_or_presenting = blocking ? Tri::yes : Tri::no;
    }
#endif
    return state;
}

} // namespace zeroday
