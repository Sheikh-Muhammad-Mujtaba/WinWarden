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
        spacing: Theme.spacing4
        RowLayout {
            Layout.fillWidth: true; Layout.preferredHeight: Theme.header
            Image { source: "qrc:/brand/zeroday-mark.png"; sourceSize.width: Theme.spacing48 * 2; sourceSize.height: Theme.spacing48 * 2; fillMode: Image.PreserveAspectFit; Layout.preferredWidth: Theme.spacing48; Layout.preferredHeight: Theme.spacing48; Accessible.ignored: true }
            UiText { visible: !root.collapsed; text: qsTr("ZeroDay\nScanner"); font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; Layout.fillWidth: true }
        }
        Repeater {
            model: root.app.pages
            ColumnLayout {
                id: entry
                required property int index
                required property var modelData
                readonly property bool startsGroup: modelData.group !== "" && (index === 0 || root.app.pages[index - 1].group !== modelData.group)
                Layout.fillWidth: true; spacing: 0
                UiText {
                    visible: !root.collapsed && entry.startsGroup
                    text: entry.modelData.group.toUpperCase(); font.pixelSize: Theme.caption; color: Theme.textMuted
                    Layout.fillWidth: true; topPadding: Theme.spacing8; bottomPadding: Theme.spacing4; leftPadding: Theme.spacing12
                }
                SidebarItem {
                    objectName: "nav" + entry.index
                    Layout.fillWidth: true; implicitHeight: Theme.buttonMd
                    label: entry.modelData.title; iconName: entry.modelData.icon
                    collapsed: root.collapsed; selected: root.app.currentPage === entry.index
                    count: entry.modelData.file === "FindingsPage" ? root.app.scanner.ui.findings.count : 0
                    onClicked: root.app.currentPage = entry.index
                }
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
