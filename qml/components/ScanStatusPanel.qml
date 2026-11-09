import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// Live progress for the file system inventory, shared by Dashboard and Scan center.
Panel {
    id: root
    required property var app
    readonly property var scan: app.scanner
    visible: scan.running || scan.scanId !== ""
    ScanProgress { Layout.fillWidth: true; visible: root.scan.running; label: root.scan.paused ? qsTr("Inventory paused") : qsTr("Counting and hashing files"); paused: root.scan.paused; eta: qsTr("Percentage and time left appear only once the total is known.") }
    UiText { text: root.scan.status; Layout.fillWidth: true; font.weight: Theme.medium }
    UiText { text: qsTr("%1 elapsed · %2 files/s average · %3 read").arg(Format.duration(root.scan.elapsedSeconds)).arg(Number(root.scan.filesPerSecond).toFixed(1)).arg(Format.bytes(root.scan.bytesRead)); color: Theme.textSecondary; Layout.fillWidth: true }
    UiText { text: Format.nativePath(root.scan.currentPath); mono: true; visible: text !== ""; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
    RowLayout { visible: root.scan.running; spacing: Theme.spacing8
        AppButton { text: root.scan.paused ? qsTr("Resume") : qsTr("Pause"); iconName: root.scan.paused ? "play" : "pause"; tip: qsTr("Pause takes effect at the next file-read boundary"); onClicked: root.scan.setPaused(!root.scan.paused) }
        AppButton { text: qsTr("Cancel scan"); iconName: "square"; variant: "danger"; onClicked: root.scan.cancelScan() }
    }
}
