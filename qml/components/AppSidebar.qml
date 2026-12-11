import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Rectangle {
    id: root
    required property var app
    property bool collapsed: false
    color: Theme.sidebarSurface
    implicitWidth: collapsed ? Theme.sidebarRail : Theme.sidebar
    // Keeps the keyboard-focused item visible when the navigation list scrolls.
    function ensureVisible(item) {
        const top = item.mapToItem(navColumn, 0, 0).y
        const bottom = top + item.height
        if (top < navList.contentY) navList.contentY = top
        else if (bottom > navList.contentY + navList.height) navList.contentY = bottom - navList.height
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: Theme.spacing8
        spacing: Theme.spacing4
        // Scrolls when the window is too short for every page and group heading.
        Flickable {
            id: navList
            Layout.fillWidth: true; Layout.fillHeight: true
            contentWidth: width; contentHeight: navColumn.implicitHeight
            clip: true; boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AppScrollBar {
                id: navBar
                objectName: "navigationScrollbar"
                policy: navList.contentHeight > navList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }
            ColumnLayout {
                id: navColumn
                objectName: "navigationContent"
                // Attached scrollbars overlay Flickable content in Qt Quick. Reserve
                // the track width so focus, hover and selection never sit beneath it.
                width: navList.width - (navBar.policy === ScrollBar.AlwaysOff ? 0 : navBar.width + Theme.spacing4)
                spacing: Theme.spacing4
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
                            Layout.fillWidth: true; topPadding: Theme.spacing12; bottomPadding: Theme.spacing4; leftPadding: Theme.spacing12
                        }
                        SidebarItem {
                            objectName: "nav" + entry.index
                            Layout.fillWidth: true; implicitHeight: Theme.navRow
                            label: entry.modelData.title; iconName: entry.modelData.icon
                            collapsed: root.collapsed; selected: root.app.currentPage === entry.index
                            count: entry.modelData.file === "FindingsPage" ? root.app.scanner.ui.findings.count : 0
                            onClicked: root.app.currentPage = entry.index
                            onActiveFocusChanged: if (activeFocus) root.ensureVisible(this)
                        }
                    }
                }
            }
        }
        RowLayout {
            objectName: "sidebarFooter"
            Layout.fillWidth: true; Layout.preferredHeight: Theme.buttonLg
            Layout.topMargin: Theme.spacing4
            AppIcon { name: root.app.storageReady ? "shield-check" : "triangle-alert"; color: root.app.storageReady ? Theme.success : Theme.warning; Layout.alignment: Qt.AlignHCenter }
            ColumnLayout {
                visible: !root.collapsed; Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: root.app.busy ? qsTr("Operation in progress") : root.app.storageReady ? qsTr("Workspace ready") : qsTr("Storage unavailable"); font.pixelSize: Theme.caption; font.weight: Theme.medium; Layout.fillWidth: true }
                UiText { text: qsTr("Local · v0.3.6-preview"); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true }
            }
        }
    }
    Rectangle { anchors.right: parent.right; width: Theme.hairline; height: parent.height; color: Theme.border }
}
