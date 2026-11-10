import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One file or folder in the Storage usage lists: name, size, full path and share.
// A Column with direct width bindings (not a ColumnLayout): a long unbroken path has a huge
// implicit width, and layout timing during delegate reuse let it overflow the window.
Column {
    id: root
    property string title: ""
    property string path: ""
    property string sizeText: ""
    property string detail: ""
    property real share: 0
    property bool openable: false
    // Largest-files rows: a pick switch for batch removal; empty pickBlocked means it can be picked.
    property bool pickable: false
    property bool picked: false
    property string pickBlocked: ""
    signal pickToggled(bool picked)
    signal reveal()
    signal copy()
    signal open()
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        ToggleSwitch {
            objectName: "pickFile"
            visible: root.pickable
            enabled: root.pickBlocked === "" || root.picked
            text: checked ? qsTr("Remove") : qsTr("Keep")
            checked: root.picked
            Accessible.name: qsTr("Pick %1 for removal").arg(root.path)
            onToggled: { root.pickToggled(checked); checked = Qt.binding(() => root.picked) }
        }
        UiText { text: root.title; font.weight: Theme.medium; Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
        UiText { text: root.sizeText; font.features: { "tnum": 1 }; wrapMode: Text.NoWrap }
        IconButton { visible: root.openable; size: "sm"; iconName: "chevron-right"; label: qsTr("Open folder"); onClicked: root.open() }
        IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: root.reveal() }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.copy() }
    }
    UiText { text: Format.nativePath(root.path); mono: true; color: Theme.textSecondary; font.pixelSize: Theme.caption; width: parent.width; wrapMode: Text.WrapAnywhere }
    UiText { visible: text !== ""; text: root.detail; color: Theme.textMuted; font.pixelSize: Theme.caption; width: parent.width }
    ShareBar { value: root.share; width: parent.width }
    Item { implicitHeight: Theme.spacing8 }
}
