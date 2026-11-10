import QtQuick
import QtQuick.Layouts
import ".."
// A category or size-range total; "Show files" lists its largest files.
Column {
    id: root
    property string label: ""
    property string detail: ""
    property real share: 0
    signal activated()
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        UiText { text: root.label; font.weight: Theme.medium; Layout.fillWidth: true; Layout.minimumWidth: 0 }
        AppButton { text: qsTr("Show files"); size: "sm"; enabled: root.enabled; onClicked: root.activated() }
    }
    UiText { text: root.detail; color: Theme.textSecondary; font.pixelSize: Theme.caption; width: parent.width }
    ShareBar { value: root.share; width: parent.width }
    Item { implicitHeight: Theme.spacing4 }
}
