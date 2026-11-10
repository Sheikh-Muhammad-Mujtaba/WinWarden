import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One leftover candidate: metadata only. The keep/remove switch asks the C++ model;
// a refused change (a running program's folder) snaps back with the reason. The
// reasons for the confidence are always shown.
Column {
    id: root
    required property var app
    required property var itemsModel
    required property var controller
    required property int index
    required property string kind
    required property string location
    required property string itemName
    required property string path
    required property string confidence
    required property var reasons
    required property string matched
    required property var files
    required property var bytes
    required property string modified
    required property bool partial
    required property bool selectable
    required property bool selected
    required property bool isProtected
    required property bool isRegistry
    required property bool isFolder
    required property string blocked
    readonly property string kindLabel: kind === "folder" ? qsTr("Folder") : kind === "registry_key" ? qsTr("Registry key")
        : kind === "uninstall_entry" ? qsTr("Uninstall entry") : qsTr("Startup entry")
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        ToggleSwitch {
            objectName: "removeLeftover"
            enabled: root.selectable || root.selected
            text: checked ? qsTr("Remove") : qsTr("Keep")
            checked: root.selected
            Accessible.name: qsTr("Mark %1 for removal").arg(root.path)
            onToggled: {
                const refusal = root.itemsModel.setSelected(root.index, checked)
                if (refusal) {
                    checked = Qt.binding(() => root.selected)
                    root.app.notify(refusal)
                }
            }
        }
        UiText { text: root.itemName; font.weight: Theme.medium; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; Layout.fillWidth: true }
        Badge {
            text: root.confidence === "high" ? qsTr("High confidence") : root.confidence === "medium" ? qsTr("Medium confidence") : qsTr("Low confidence")
            kind: root.confidence === "low" ? "warning" : "info"
        }
        UiText { visible: root.isFolder; text: Format.bytes(root.bytes); font.weight: Theme.medium }
        IconButton { visible: root.isFolder; size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: if (!root.controller.reveal(root.path)) root.app.notify(root.controller.status) }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.app.scanner.ui.copyText(root.path) }
    }
    UiText { text: Format.nativePath(root.path); mono: true; width: parent.width; wrapMode: Text.WrapAnywhere }
    UiText {
        width: parent.width; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        text: root.kindLabel + " · " + root.location
            + (root.isFolder ? qsTr(" · %1 files · modified %2").arg(Format.count(root.files)).arg(root.modified || "—")
                             : (root.modified ? qsTr(" · last written %1").arg(root.modified) : ""))
    }
    Repeater {
        model: root.reasons
        UiText {
            required property string modelData
            width: root.width; text: qsTr("Why: %1").arg(modelData); color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        }
    }
    UiText {
        visible: root.confidence === "low" && !root.isProtected
        width: parent.width; wrapMode: Text.WordWrap; color: Theme.warning; font.pixelSize: Theme.caption
        text: qsTr("Warning: there is no positive sign this was left behind. Check what it is before marking it.")
    }
    Flow {
        width: parent.width; spacing: Theme.spacing8
        Badge { visible: root.isProtected; text: qsTr("Not selectable: in use"); kind: "warning"; iconName: "lock" }
        Badge { visible: root.isRegistry; text: qsTr("Needs a verified backup before removal"); kind: "info" }
        Badge { visible: root.partial; text: qsTr("Partly measured"); kind: "warning" }
    }
    Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
}
