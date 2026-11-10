import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One file in the AI history or Old logs view: metadata only, never contents.
// Files in use (this app's log, a running app) can't be selected.
Column {
    id: root
    required property var app
    required property var itemsModel
    required property var controller
    required property int index
    required property string path
    required property string name
    required property string folder
    required property string appName
    required property var size
    required property string modified
    required property var ageDays
    required property bool selected
    required property bool selectable
    required property string blocked
    required property bool reportOnly
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        ToggleSwitch {
            objectName: "selectItem"
            enabled: root.selectable || root.selected
            text: checked ? qsTr("Selected") : qsTr("Not selected")
            checked: root.selected
            Accessible.name: qsTr("Select %1").arg(root.path)
            onToggled: {
                const refusal = root.itemsModel.setSelected(root.index, checked)
                if (refusal) {
                    checked = Qt.binding(() => root.selected)
                    root.app.notify(refusal)
                }
            }
        }
        UiText { text: root.name; font.weight: Theme.medium; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; Layout.fillWidth: true }
        UiText { text: Format.bytes(root.size); font.weight: Theme.medium }
        IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: if (!root.controller.reveal(root.path)) root.app.notify(root.controller.status) }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.app.scanner.ui.copyText(root.path) }
    }
    UiText { text: Format.nativePath(root.path); mono: true; width: parent.width; wrapMode: Text.WrapAnywhere }
    Flow {
        width: parent.width; spacing: Theme.spacing8
        UiText { text: qsTr("%1 · modified %2 · %3 days old").arg(root.appName).arg(root.modified || "—").arg(root.ageDays); color: Theme.textSecondary; font.pixelSize: Theme.caption }
        Badge { visible: root.blocked !== ""; text: root.blocked; kind: "warning"; iconName: "lock" }
        Badge { visible: root.reportOnly; text: qsTr("Report only"); kind: "info" }
    }
    Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
}
