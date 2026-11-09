import QtQuick
import QtQuick.Layouts
import ".."
// A category or size-range total; "Show files" lists its largest files.
ColumnLayout {
    id: root
    property string label: ""
    property string detail: ""
    property real share: 0
    signal activated()
    spacing: Theme.spacing4
    RowLayout {
        Layout.fillWidth: true; spacing: Theme.spacing8
        UiText { text: root.label; font.weight: Theme.medium; Layout.fillWidth: true }
        AppButton { text: qsTr("Show files"); size: "sm"; enabled: root.enabled; onClicked: root.activated() }
    }
    UiText { text: root.detail; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    ShareBar { value: root.share; Layout.fillWidth: true }
    Item { implicitHeight: Theme.spacing4 }
}
