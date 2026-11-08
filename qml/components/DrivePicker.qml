import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
ColumnLayout {
    id: root
    property var drives: []
    property bool busy: false
    property bool available: true
    signal refresh()
    signal selected(string path)
    readonly property var drive: picker.currentIndex >= 0 && picker.currentIndex < drives.length ? drives[picker.currentIndex] : ({})
    spacing: Theme.spacing12
    RowLayout {
        Layout.fillWidth: true
        AppComboBox { id: picker; objectName: "drivePicker"; Layout.fillWidth: true; label: root.busy ? qsTr("Detecting drives…") : qsTr("Choose a drive"); model: root.drives.map(d => [d.name, d.root, d.kind].filter((part, index, parts) => part && parts.indexOf(part) === index).join(" · ")); enabled: !root.busy && root.drives.length > 0 }
        AppButton { text: qsTr("Refresh"); iconName: "refresh-cw"; loading: root.busy; enabled: !root.busy; tip: qsTr("Detect connected local drives"); onClicked: root.refresh() }
    }
    RowLayout {
        Layout.fillWidth: true
        AppIcon { name: "hard-drive" }
        UiText { Layout.fillWidth: true; text: !root.drive.root ? qsTr("No local drives detected. Refresh or choose a folder.")
                : !root.drive.ready ? qsTr("This drive is unavailable.")
                : qsTr("%1 free of %2").arg(Format.bytes(root.drive.bytesAvailable)).arg(Format.bytes(root.drive.bytesTotal)); color: Theme.textSecondary; font.pixelSize: Theme.caption }
        AppButton { text: qsTr("Scan entire drive"); size: "sm"; enabled: root.available && !!root.drive.ready; tip: qsTr("Select %1 as the inventory target; Start inventory begins the scan.").arg(root.drive.root || ""); onClicked: root.selected(root.drive.root) }
    }
    ProgressBar {
        id: usage
        visible: !!root.drive.ready
        Layout.fillWidth: true; implicitHeight: Theme.progressHeight
        value: root.drive.bytesTotal > 0 ? 1 - root.drive.bytesAvailable / root.drive.bytesTotal : 0
        Accessible.name: qsTr("Drive space used")
        background: Rectangle { color: Theme.border; radius: Theme.radiusSm }
        contentItem: Item { Rectangle { color: Theme.textSecondary; radius: Theme.radiusSm; width: usage.visualPosition * parent.width; height: parent.height } }
    }
}
