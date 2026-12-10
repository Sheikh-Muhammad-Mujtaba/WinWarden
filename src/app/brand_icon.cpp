#include "app/brand_icon.hpp"

#include <QGuiApplication>
#include <QSettings>
#include <QStyleHints>

namespace zeroday {

bool systemSurfaceIsDark() {
#ifdef Q_OS_WIN
    const QSettings personalize(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                                QSettings::NativeFormat);
    // Absent on old builds, whose taskbar is dark.
    return personalize.value(QStringLiteral("SystemUsesLightTheme"), 0).toInt() == 0;
#else
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#endif
}

QString brandIconPath() {
    return systemSurfaceIsDark() ? QStringLiteral(":/brand/winwarden-dark.ico") : QStringLiteral(":/brand/winwarden.ico");
}

} // namespace zeroday
