import QtQuick
import QtQuick.Layouts
import ".."
// One file or folder in the Storage usage lists: name, size, full path and share.
ColumnLayout {
    id: root
    property string title: ""
    property string path: ""
    property string sizeText: ""
    property string detail: ""
    property real share: 0
    property bool openable: false
    signal reveal()
    signal copy()
    signal open()
    spacing: Theme.spacing4
    RowLayout {
        Layout.fillWidth: true; spacing: Theme.spacing8
        UiText { text: root.title; font.weight: Theme.medium; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
        UiText { text: root.sizeText; font.features: { "tnum": 1 }; wrapMode: Text.NoWrap }
        IconButton { visible: root.openable; size: "sm"; iconName: "chevron-right"; label: qsTr("Open folder"); onClicked: root.open() }
        IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: root.reveal() }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.copy() }
    }
    UiText { text: root.path; mono: true; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { visible: text !== ""; text: root.detail; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    ShareBar { value: root.share; Layout.fillWidth: true }
    Item { implicitHeight: Theme.spacing8 }
}
