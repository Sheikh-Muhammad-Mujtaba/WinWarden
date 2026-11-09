#pragma once
#include "core/notification_policy.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace zeroday {

// Keeps the in-app notification history and decides which events also become a
// Windows pop-up. It never shows UI itself: the tray (executable only) listens to
// popupRequested(). Text holds counts, never file paths.
class NotificationCenter final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(int unread READ unread NOTIFY changed)
    Q_PROPERTY(QVariantMap preferences READ preferences NOTIFY settingsChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY settingsChanged)
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY settingsChanged)
public:
    NotificationCenter(bool ready, QString database, QObject* parent = nullptr);

    QVariantList items() const { return items_; }
    int unread() const;
    QVariantMap preferences() const;
    bool trayAvailable() const { return tray_available_; }
    bool closeToTray() const { return close_to_tray_ && tray_available_; }
    void setCloseToTray(bool value);
    void setTrayAvailable(bool value);

    // Records an event and, if the policy allows, asks for a pop-up.
    void post(NoticeKind kind, NoticeSeverity severity, const QString& title, const QString& body, const QString& link = {});

    Q_INVOKABLE void markRead(const QString& id);
    Q_INVOKABLE void markAllRead();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void setPopupEnabled(const QString& kind, bool enabled);
    Q_INVOKABLE void setMinimumSeverity(const QString& severity);
    Q_INVOKABLE void setQuietHours(bool enabled, int startHour, int endHour);
    // Tests only: forget the last pop-up time so the rate limit starts fresh.
    void resetPopupTimer() { last_popup_.invalidate(); }

signals:
    void changed();
    void settingsChanged();
    void popupRequested(const QString& title, const QString& body, const QString& severity, const QString& link);

private:
    void load();
    void savePreferences();
    bool ready_ = false;
    bool tray_available_ = false;
    bool close_to_tray_ = false;
    QString database_;
    QVariantList items_;
    NoticePreferences prefs_;
    QElapsedTimer last_popup_;
};

} // namespace zeroday
