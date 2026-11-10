import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One group of identical files with a keep/remove switch per copy. The switch
// asks the C++ model; a refused change (it would remove every copy) snaps back.
ColumnLayout {
    id: root
    required property var app
    required property int index
    required property string sha256
    required property var size
    required property var wasted
    required property int copyCount
    required property var copies
    required property int selected
    required property string reason
    required property bool openFinding
    readonly property var controller: app.scanner.duplicates
    spacing: Theme.spacing8
    RowLayout {
        Layout.fillWidth: true; spacing: Theme.spacing8
        UiText {
            Layout.fillWidth: true; font.weight: Theme.medium
            text: qsTr("%1 identical copies · %2 each · %3 could be freed").arg(root.copyCount).arg(Format.bytes(root.size)).arg(Format.bytes(root.wasted))
        }
        Badge { visible: root.selected > 0; kind: "warning"; text: qsTr("%1 marked to remove").arg(root.selected) }
    }
    UiText { text: "SHA-256 " + root.sha256; mono: true; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { visible: root.reason !== ""; text: root.reason; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    InlineBanner { visible: root.openFinding; Layout.fillWidth: true; kind: "warning"; text: qsTr("A finding for this content still needs review in Findings. Copies are not pre-selected.") }
    Repeater {
        model: root.copies
        ColumnLayout {
            id: copyRow
            required property var modelData
            required property int index
            Layout.fillWidth: true; spacing: Theme.spacing4
            RowLayout {
                Layout.fillWidth: true; spacing: Theme.spacing8
                ToggleSwitch {
                    objectName: "removeCopy"
                    text: checked ? qsTr("Remove") : qsTr("Keep")
                    checked: copyRow.modelData.remove
                    Accessible.name: qsTr("Mark %1 for removal").arg(copyRow.modelData.path)
                    onToggled: {
                        if (!root.controller.setRemove(root.index, copyRow.index, checked)) {
                            checked = Qt.binding(() => copyRow.modelData.remove)
                            root.app.notify(root.controller.status)
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: if (!root.controller.reveal(copyRow.modelData.path)) root.app.notify(root.controller.status) }
                IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.app.scanner.ui.copyText(copyRow.modelData.path) }
            }
            UiText { text: Format.nativePath(copyRow.modelData.path); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                UiText { text: qsTr("Modified %1 · created %2").arg(copyRow.modelData.modified || "—").arg(copyRow.modelData.created || "—"); color: Theme.textSecondary; font.pixelSize: Theme.caption }
                Badge { visible: copyRow.modelData.protected; kind: "warning"; text: qsTr("Protected location: choose only if you are sure") }
                Badge { visible: copyRow.modelData.disposable; kind: "info"; text: qsTr("Downloads, Desktop or Temp") }
                Badge { visible: copyRow.modelData.links > 0; kind: "info"; text: qsTr("%1 more hard-linked names (same file)").arg(copyRow.modelData.links) }
            }
        }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.border }
}
