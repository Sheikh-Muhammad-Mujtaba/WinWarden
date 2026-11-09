#pragma once
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QWindow>

namespace zeroday {
class ScanController;

// Windows notification-area icon and pop-ups (PLAN.md §13). Lives in the executable
// only, because QSystemTrayIcon needs Qt Widgets. Pop-ups show counts, not paths.
class TrayController final : public QObject {
    Q_OBJECT
public:
    TrayController(ScanController& scanner, QObject* rootWindow, QObject* parent = nullptr);
    static bool available() { return QSystemTrayIcon::isSystemTrayAvailable(); }

private:
    void showWindow();
    void openPage(const QString& page);
    void refreshTooltip();

    ScanController& scanner_;
    QPointer<QObject> root_;
    QPointer<QWindow> window_;
    QSystemTrayIcon icon_;
    QMenu menu_;
    QString last_link_;
    bool told_about_tray_ = false;
};
} // namespace zeroday
