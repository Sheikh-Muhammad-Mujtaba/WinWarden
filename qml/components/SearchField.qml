import QtQuick
import QtQuick.Controls
import ".."
TextField {
    id: control
    property string label: qsTr("Search")
    implicitHeight: Theme.buttonMd
    leftPadding: Theme.spacing48; rightPadding: Theme.spacing32
    font.family: Theme.sans; font.pixelSize: Theme.body
    color: Theme.textPrimary; placeholderTextColor: Theme.textMuted
    placeholderText: label; selectByMouse: true
    selectionColor: Theme.accent; selectedTextColor: Theme.onAccent
    Accessible.name: label
    background: Rectangle { color: Theme.surface; radius: Theme.radiusSm; border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline; border.color: control.activeFocus ? Theme.accent : control.hovered ? Theme.borderStrong : Theme.border }
    AppIcon { anchors.left: parent.left; anchors.leftMargin: Theme.spacing16; anchors.verticalCenter: parent.verticalCenter; name: "search" }
    IconButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; size: "sm"; iconName: "x"; label: qsTr("Clear search"); visible: control.text !== ""; onClicked: control.clear() }
}
