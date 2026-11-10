import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One dependency folder: metadata only. The keep/remove switch asks the C++ model;
// a refused change (installed app, empty folder) snaps back with the reason.
Column {
    id: root
    required property var app
    required property var foldersModel
    required property var controller
    required property int index
    required property string path
    required property string project
    required property string kind
    required property string manager
    required property string lockfiles
    required property bool manifest
    required property var files
    required property var bytes
    required property var onDisk
    required property var hardLinks
    required property var shared
    required property var linksSkipped
    required property var unreadable
    required property string lastActivity
    required property var ageDays
    required property var warnings
    required property bool selectable
    required property bool needsTick
    required property bool selected
    required property string regeneratedBy
    required property bool partial
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        ToggleSwitch {
            objectName: "removeFolder"
            enabled: root.selectable || root.selected
            text: checked ? qsTr("Remove") : qsTr("Keep")
            checked: root.selected
            Accessible.name: qsTr("Mark %1 for removal").arg(root.path)
            onToggled: {
                const refusal = root.foldersModel.setSelected(root.index, checked)
                if (refusal) {
                    checked = Qt.binding(() => root.selected)
                    root.app.notify(refusal)
                }
            }
        }
        UiText { text: root.kind; font.weight: Theme.medium; mono: true; elide: Text.ElideRight; wrapMode: Text.NoWrap; Layout.fillWidth: true }
        UiText { text: Format.bytes(root.bytes); font.weight: Theme.medium }
        IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: if (!root.controller.reveal(root.path)) root.app.notify(root.controller.status) }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.app.scanner.ui.copyText(root.path) }
    }
    UiText { text: Format.nativePath(root.path); mono: true; width: parent.width; wrapMode: Text.WrapAnywhere }
    UiText {
        width: parent.width; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        text: qsTr("%1 files · %2 on disk · last changed %3 (%4 days ago)").arg(Format.count(root.files)).arg(Format.bytes(root.onDisk))
            .arg(root.lastActivity || "—").arg(root.ageDays)
    }
    UiText {
        width: parent.width; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        text: (root.manager ? qsTr("Package manager: %1 · ").arg(root.manager) : "")
            + (root.lockfiles ? qsTr("Lockfile: %1").arg(root.lockfiles) : qsTr("Lockfile: none"))
            + (root.manifest ? "" : qsTr(" · no manifest"))
            + qsTr(" · re-created by %1").arg(root.regeneratedBy)
    }
    Flow {
        width: parent.width; spacing: Theme.spacing8
        Badge { visible: !root.selectable; text: qsTr("Not selectable"); kind: "warning"; iconName: "lock" }
        Badge { visible: root.selectable && root.needsTick; text: qsTr("Select one by one"); kind: "info" }
        Badge { visible: root.partial; text: qsTr("Partly measured"); kind: "warning" }
        Badge { visible: root.hardLinks > 0; text: qsTr("%1 hard-linked names counted once").arg(Format.count(root.hardLinks)); kind: "info" }
        Badge { visible: root.shared > 0; text: qsTr("%1 files shared with another folder").arg(Format.count(root.shared)); kind: "info" }
        Badge { visible: root.linksSkipped > 0; text: qsTr("%1 links not followed").arg(Format.count(root.linksSkipped)); kind: "info" }
    }
    Repeater {
        model: root.warnings
        UiText {
            required property string modelData
            width: root.width; text: qsTr("Warning: %1").arg(modelData); color: Theme.warning; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        }
    }
    UiText { text: qsTr("Project: %1").arg(root.project); mono: true; color: Theme.textMuted; font.pixelSize: Theme.caption; width: parent.width; wrapMode: Text.WrapAnywhere }
    Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
}
