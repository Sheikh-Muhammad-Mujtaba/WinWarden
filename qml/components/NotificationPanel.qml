import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// In-app notification history opened from the header bell.
Popup {
    id: root
    objectName: "notificationPanel"
    required property var app
    readonly property var center: app.scanner.notifications
    width: Math.min(Theme.commandWidth, (parent ? parent.width : Theme.commandWidth) - Theme.spacing48)
    padding: Theme.spacing16; focus: true
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusMd }
    function kindFor(severity) { return severity === "high" ? "High" : severity === "warning" ? "warning" : "info" }
    contentItem: ColumnLayout {
        spacing: Theme.spacing12
        RowLayout {
            Layout.fillWidth: true
            UiText { text: qsTr("Notifications"); font.weight: Theme.semibold; Layout.fillWidth: true }
            AppButton { text: qsTr("Mark all read"); size: "sm"; variant: "ghost"; enabled: root.center.unread > 0; onClicked: root.center.markAllRead() }
            AppButton { text: qsTr("Clear"); size: "sm"; variant: "ghost"; enabled: root.center.items.length > 0; onClicked: root.center.clear() }
        }
        UiText { visible: root.center.items.length === 0; text: qsTr("No notifications yet. Finished scans and items to review appear here."); color: Theme.textMuted; Layout.fillWidth: true }
        ListView {
            id: list
            Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.popupHeight)
            visible: root.center.items.length > 0
            clip: true; model: root.center.items; spacing: Theme.spacing8
            ScrollBar.vertical: AppScrollBar {}
            delegate: DataRow {
                required property var modelData
                width: list.width; implicitHeight: body.implicitHeight + Theme.spacing16
                Accessible.name: modelData.title + ", " + modelData.body
                onClicked: { root.center.markRead(modelData.id); if (modelData.link) root.app.openPage(modelData.link); root.close() }
                contentItem: ColumnLayout {
                    id: body; spacing: Theme.spacing4
                    RowLayout {
                        Layout.fillWidth: true
                        Badge { text: modelData.severity; kind: root.kindFor(modelData.severity) }
                        UiText { text: modelData.title; font.weight: modelData.read ? Theme.regular : Theme.semibold; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                        UiText { text: modelData.read ? "" : qsTr("New"); color: Theme.accent; font.pixelSize: Theme.caption }
                    }
                    UiText { text: modelData.body; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                    UiText { text: Format.date(modelData.created); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                }
            }
        }
    }
}
