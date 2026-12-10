import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
AppButton {
    id: control
    property bool collapsed: false
    property int count: 0
    property bool selected: false
    property string label: ""
    variant: "ghost"
    implicitHeight: Theme.navRow
    tip: collapsed ? label : ""
    leftPadding: collapsed ? 0 : Theme.spacing12
    rightPadding: collapsed ? 0 : Theme.spacing12
    Accessible.name: label
    contentItem: RowLayout {
        spacing: Theme.spacing12
        AppIcon {
            name: control.iconName; color: control.selected ? Theme.accent : Theme.textSecondary
            Layout.alignment: Qt.AlignVCenter | (control.collapsed ? Qt.AlignHCenter : Qt.AlignLeft)
            Layout.fillWidth: control.collapsed; Layout.preferredWidth: Theme.icon; Layout.maximumWidth: control.collapsed ? -1 : Theme.icon
        }
        UiText { text: control.label; visible: !control.collapsed; Layout.fillWidth: true; font.pixelSize: Theme.label; color: control.selected ? Theme.textPrimary : Theme.textSecondary; wrapMode: Text.NoWrap; elide: Text.ElideRight }
        UiText { text: control.count > 999 ? qsTr("999+") : String(control.count); visible: !control.collapsed && control.count > 0; color: Theme.accent; font.pixelSize: Theme.caption; font.features: { "tnum": 1 } }
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: control.selected || control.down ? Theme.surfaceHover : control.hovered ? Theme.surfaceRaised : Theme.transparent
        border.width: control.activeFocus ? Theme.focusWidth : 0
        border.color: Theme.accent
        Rectangle { visible: control.selected; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; width: Theme.spacing4; height: Theme.icon; radius: Theme.radiusSm; color: Theme.accent }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }
}
