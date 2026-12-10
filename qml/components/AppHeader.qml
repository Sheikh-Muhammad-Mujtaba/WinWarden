import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
// Title bar. With a custom window frame (Windows) it is also the caption: the free space drags
// the window, and the C++ hit test (src/app/window_chrome.cpp) finds it by the object names below.
Rectangle {
    id: root
    objectName: "titleBar"
    required property var app
    readonly property bool wide: width >= Theme.sidebarCollapse
    readonly property bool roomy: width >= Theme.wide
    color: Theme.surface
    implicitHeight: Theme.titleBar
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Theme.hairline; color: Theme.border }
    RowLayout {
        anchors.fill: parent; anchors.leftMargin: Theme.spacing16; anchors.rightMargin: root.app.customChrome ? Theme.spacing8 : Theme.spacing16
        spacing: Theme.spacing8
        Image { source: Theme.dark ? "qrc:/brand/winwarden-mark-dark.png" : "qrc:/brand/winwarden-mark.png"; sourceSize.width: Theme.iconLg * 2; sourceSize.height: Theme.iconLg * 2; fillMode: Image.PreserveAspectFit; Layout.preferredWidth: Theme.iconLg; Layout.preferredHeight: Theme.iconLg; Accessible.ignored: true }
        UiText { visible: root.wide; text: qsTr("WinWarden"); font.weight: Theme.semibold; wrapMode: Text.NoWrap }
        AppIcon { name: "chevron-right"; visible: root.wide; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm }
        UiText { objectName: "breadcrumb"; text: root.app.pages[root.app.currentPage].title; color: Theme.textSecondary; elide: Text.ElideRight; wrapMode: Text.NoWrap; Layout.fillWidth: true; Layout.minimumWidth: 0 }
        HeaderSearch { objectName: "headerSearch"; showText: root.roomy; onClicked: root.app.openCommands() }
        IconButton { objectName: "themeToggle"; size: "sm"; iconName: Theme.dark ? "sun" : "moon"; label: Theme.dark ? qsTr("Switch to light appearance") : qsTr("Switch to dark appearance"); onClicked: root.app.scanner.darkTheme = !root.app.scanner.darkTheme }
        Badge { visible: root.app.scanner.elevation.elevated; objectName: "adminBadge"; text: root.roomy ? qsTr("Administrator") : qsTr("Admin"); kind: "success" }
        AppButton {
            objectName: "limitedMode"; visible: !root.app.scanner.elevation.elevated; size: "sm"; iconName: "lock"
            text: root.roomy ? qsTr("Limited mode") : ""
            tip: qsTr("Running without administrator rights. Click to restart as administrator (Windows will ask).")
            Accessible.name: qsTr("Limited mode, restart as administrator")
            onClicked: root.app.scanner.elevation.restartElevated()
        }
        IconButton {
            id: bell; objectName: "notificationBell"; size: "sm"; iconName: "bell"
            label: root.app.scanner.notifications.unread > 0 ? qsTr("Notifications, %1 unread").arg(root.app.scanner.notifications.unread) : qsTr("Notifications")
            onClicked: notifications.open()
            Rectangle {
                visible: root.app.scanner.notifications.unread > 0
                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: Theme.spacing4
                width: Theme.spacing8; height: Theme.spacing8; radius: Theme.spacing4; color: Theme.accent
            }
        }
        RowLayout {
            objectName: "windowControls"; visible: root.app.customChrome; spacing: Theme.spacing4
            Layout.leftMargin: Theme.spacing8
            WindowButton { objectName: "titleMinimize"; iconName: "minus"; label: qsTr("Minimize"); onClicked: root.app.showMinimized() }
            WindowButton {
                objectName: "titleMaximize"
                iconName: root.app.maximized ? "restore" : "square"
                label: root.app.maximized ? qsTr("Restore") : qsTr("Maximize")
                forcedHover: root.app.chromeMaxHover; forcedDown: root.app.chromeMaxPressed
                onClicked: root.app.toggleMaximized()
            }
            WindowButton { objectName: "titleClose"; iconName: "x"; label: qsTr("Close"); danger: true; onClicked: root.app.close() }
        }
    }
    NotificationPanel { id: notifications; app: root.app; x: root.width - width - Theme.spacing16; y: root.height }
}
