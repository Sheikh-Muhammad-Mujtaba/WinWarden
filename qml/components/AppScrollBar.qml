import QtQuick
import QtQuick.Controls
import ".."
ScrollBar {
    id: control
    implicitWidth: Theme.spacing12
    implicitHeight: Theme.spacing12
    padding: Theme.focusWidth
    minimumSize: Theme.scrollMinimum
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: qsTr("Scroll content")
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    contentItem: Rectangle {
        implicitWidth: Theme.progressHeight
        implicitHeight: Theme.spacing24
        radius: Theme.radiusSm
        color: control.pressed || control.activeFocus ? Theme.accent : control.hovered ? Theme.textSecondary : Theme.borderStrong
        visible: control.size < 1
        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }
    background: Rectangle { color: control.active || control.hovered ? Theme.surfaceRaised : Theme.transparent; radius: Theme.radiusSm }
}
