import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Rectangle {
    id: root
    required property var app
    color: Theme.background
    implicitHeight: Theme.header
    RowLayout {
        anchors.fill: parent; anchors.leftMargin: Theme.spacing24; anchors.rightMargin: Theme.spacing24
        spacing: Theme.spacing12
        UiText { text: qsTr("Workspace"); color: Theme.textMuted; visible: root.width >= Theme.compact - Theme.sidebarRail }
        AppIcon { name: "chevron-right"; visible: root.width >= Theme.compact - Theme.sidebarRail; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm }
        UiText { text: root.app.pages[root.app.currentPage].title; font.weight: Theme.medium; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
        AppButton { text: qsTr("Search commands"); size: "sm"; iconName: "search"; tip: qsTr("Find a page or action · Ctrl+K"); onClicked: root.app.openCommands() }
        IconButton { iconName: Theme.dark ? "sun" : "moon"; label: Theme.dark ? qsTr("Switch to light appearance") : qsTr("Switch to dark appearance"); onClicked: root.app.scanner.darkTheme = !root.app.scanner.darkTheme }
        Badge { visible: root.app.scanner.elevation.elevated; objectName: "adminBadge"; text: qsTr("Administrator"); kind: "success" }
        AppButton {
            objectName: "limitedMode"; visible: !root.app.scanner.elevation.elevated; size: "sm"; iconName: "lock"
            text: root.width >= Theme.compact ? qsTr("Limited mode") : ""
            tip: qsTr("Running without administrator rights. Click to restart as administrator (Windows will ask).")
            onClicked: root.app.scanner.elevation.restartElevated()
        }
        IconButton {
            id: bell; objectName: "notificationBell"; iconName: "bell"
            label: root.app.scanner.notifications.unread > 0 ? qsTr("Notifications, %1 unread").arg(root.app.scanner.notifications.unread) : qsTr("Notifications")
            onClicked: notifications.open()
            Rectangle {
                visible: root.app.scanner.notifications.unread > 0
                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: Theme.spacing4
                width: Theme.spacing8; height: Theme.spacing8; radius: Theme.spacing4; color: Theme.accent
            }
        }
        IconButton { id: profile; iconName: "ellipsis"; label: qsTr("Workspace menu"); onClicked: menu.open() }
    }
    NotificationPanel { id: notifications; app: root.app; x: root.width - width - Theme.spacing24; y: root.height - Theme.spacing8 }
    Popup {
        id: menu; x: root.width - width - Theme.spacing24; y: root.height - Theme.spacing8
        width: Theme.sidebar + Theme.spacing48; padding: Theme.spacing16
        focus: true
        background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusMd }
        contentItem: ColumnLayout {
            spacing: Theme.spacing8
            UiText { text: qsTr("Local workspace"); font.weight: Theme.semibold; Layout.fillWidth: true }
            UiText { text: qsTr("No cloud account or uploads"); color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true }
            UiText { text: qsTr("Windows account: %1").arg(root.app.scanner.elevation.account || qsTr("unknown")); color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            AppButton { text: qsTr("Preferences"); iconName: "settings"; variant: "ghost"; Layout.fillWidth: true; onClicked: { root.app.openPage("SettingsPage"); menu.close() } }
            AppButton { text: qsTr("Copy database path"); iconName: "copy"; variant: "ghost"; Layout.fillWidth: true; onClicked: { root.app.scanner.ui.copyText(root.app.storagePath); menu.close() } }
        }
    }
}
