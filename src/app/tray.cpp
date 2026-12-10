#include "app/tray.hpp"

#include "app/brand_icon.hpp"
#include "app/job_runner.hpp"
#include "app/notifications.hpp"
#include "app/scan_controller.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QStyleHints>
#include <QMetaObject>

namespace zeroday {

TrayController::TrayController(ScanController& scanner, QObject* rootWindow, QObject* parent)
    : QObject(parent), scanner_(scanner), root_(rootWindow), window_(qobject_cast<QWindow*>(rootWindow)) {
    auto& notices = scanner_.notificationCenter();
    auto* jobs = qobject_cast<JobRunner*>(scanner_.jobs());
    icon_.setIcon(QIcon(brandIconPath()));
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { icon_.setIcon(QIcon(brandIconPath())); });
    menu_.addAction(tr("Open WinWarden"), this, &TrayController::showWindow);
    menu_.addAction(tr("Start quick scan"), this, [this, jobs] {
        if (jobs) jobs->startProfile(QStringLiteral("quick"), {});
    });
    menu_.addAction(tr("Stop all checks"), this, [jobs] { if (jobs) jobs->cancelAll(); });
    menu_.addSeparator();
    menu_.addAction(tr("Quit"), this, [this] {
        // A running Windows repair cannot be safely stopped, so the app does not quit under it.
        if (scanner_.maintenanceController().repairRunning()) {
            icon_.showMessage(tr("A repair is running"),
                              tr("WinWarden stays open until the Windows repair finishes, because it cannot be safely stopped."),
                              QSystemTrayIcon::Warning);
            return;
        }
        if (scanner_.backup()->property("running").toBool()) {
            icon_.showMessage(tr("A backup is running"),
                              tr("WinWarden stays open until Windows finishes the image backup."),
                              QSystemTrayIcon::Warning);
            return;
        }
        QCoreApplication::quit();
    });
    icon_.setContextMenu(&menu_);
    connect(&icon_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) showWindow();
    });
    connect(&icon_, &QSystemTrayIcon::messageClicked, this, [this] {
        showWindow();
        if (!last_link_.isEmpty()) openPage(last_link_);
    });
    connect(&notices, &NotificationCenter::popupRequested, this,
            [this](const QString& title, const QString& body, const QString& severity, const QString& link) {
        last_link_ = link;
        const auto kind = severity == QStringLiteral("high") ? QSystemTrayIcon::Critical
                        : severity == QStringLiteral("warning") ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information;
        icon_.showMessage(title, body, kind);
    });
    connect(&notices, &NotificationCenter::changed, this, &TrayController::refreshTooltip);
    if (jobs) connect(jobs, &JobRunner::changed, this, &TrayController::refreshTooltip);
    if (window_) {
        connect(window_, &QWindow::visibleChanged, this, [this, &notices](bool visible) {
            if (visible || told_about_tray_ || !notices.closeToTray()) return;
            told_about_tray_ = true;
            last_link_.clear();
            icon_.showMessage(tr("Still running"), tr("WinWarden keeps running in the notification area. "
                                                      "Right-click the icon to open it or quit."),
                              QSystemTrayIcon::Information);
        });
    }
    refreshTooltip();
    icon_.show();
}

void TrayController::showWindow() {
    if (!window_) return;
    window_->show();
    window_->raise();
    window_->requestActivate();
}

void TrayController::openPage(const QString& page) {
    if (root_) QMetaObject::invokeMethod(root_, "openPage", Q_ARG(QVariant, QVariant(page)));
}

void TrayController::refreshTooltip() {
    const auto* jobs = qobject_cast<JobRunner*>(scanner_.jobs());
    const int running = jobs ? (jobs->current().isEmpty() ? 0 : 1) + jobs->queued() : 0;
    const int unread = scanner_.notificationCenter().unread();
    QString text = tr("WinWarden");
    text += running ? tr(" — %1 check(s) running or waiting").arg(running) : tr(" — idle");
    if (unread) text += tr(" — %1 unread notification(s)").arg(unread);
    icon_.setToolTip(text);
}

} // namespace zeroday
