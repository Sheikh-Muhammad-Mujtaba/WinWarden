import QtQuick
import QtQuick.Layouts
import ".."
Rectangle {
    id: root
    required property var app
    property bool collapsed: false
    color: Theme.surface
    implicitWidth: collapsed ? Theme.sidebarRail : Theme.sidebar
    ColumnLayout {
        anchors.fill: parent; anchors.margins: Theme.spacing12
        spacing: Theme.spacing8
        RowLayout {
            Layout.fillWidth: true; Layout.preferredHeight: Theme.header
            Image { source: "qrc:/brand/zeroday-mark.png"; sourceSize.width: Theme.spacing48 * 2; sourceSize.height: Theme.spacing48 * 2; fillMode: Image.PreserveAspectFit; Layout.preferredWidth: Theme.spacing48; Layout.preferredHeight: Theme.spacing48; Accessible.ignored: true }
            UiText { visible: !root.collapsed; text: qsTr("ZeroDay\nScanner"); font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; Layout.fillWidth: true }
        }
        UiText { visible: !root.collapsed; text: qsTr("WORKSPACE"); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; topPadding: Theme.spacing16; bottomPadding: Theme.spacing8; leftPadding: Theme.spacing12 }
        Repeater {
            model: root.app.pages
            SidebarItem {
                required property int index
                required property var modelData
                objectName: "nav" + index
                Layout.fillWidth: true
                label: modelData.title; iconName: modelData.icon
                collapsed: root.collapsed; selected: root.app.currentPage === index
                count: index === 2 ? root.app.scanner.ui.findings.count : 0
                onClicked: root.app.currentPage = index
            }
        }
        Item { Layout.fillHeight: true }
        RowLayout {
            objectName: "sidebarFooter"
            Layout.fillWidth: true; Layout.preferredHeight: Theme.buttonLg
            AppIcon { name: root.app.storageReady ? "shield-check" : "triangle-alert"; color: root.app.storageReady ? Theme.success : Theme.warning; Layout.alignment: Qt.AlignHCenter }
            ColumnLayout {
                visible: !root.collapsed; Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: root.app.busy ? qsTr("Operation in progress") : root.app.storageReady ? qsTr("Workspace ready") : qsTr("Storage unavailable"); font.pixelSize: Theme.caption; Layout.fillWidth: true }
                UiText { text: qsTr("Local · v0.1.0-dev"); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true }
            }
        }
    }
    Rectangle { anchors.right: parent.right; width: Theme.hairline; height: parent.height; color: Theme.border }
}
