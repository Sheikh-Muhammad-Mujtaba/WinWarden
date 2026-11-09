import QtQuick
import QtQuick.Controls
import ".."
TextField {
    id: control
    property string label: ""
    implicitHeight: Theme.buttonMd
    leftPadding: Theme.spacing12; rightPadding: Theme.spacing12
    font.family: Theme.sans; font.pixelSize: Theme.body
    color: Theme.textPrimary; placeholderTextColor: Theme.textMuted
    placeholderText: label; selectByMouse: true
    selectionColor: Theme.accent; selectedTextColor: Theme.onAccent
    Accessible.name: label
    background: Rectangle { color: Theme.surface; radius: Theme.radiusSm; border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline; border.color: control.activeFocus ? Theme.accent : control.hovered ? Theme.borderStrong : Theme.border }
}
