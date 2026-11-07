import QtQuick
import QtQuick.Controls
import ".."
ItemDelegate {
    id: control
    property bool selected: false
    implicitHeight: Theme.rowHeight
    leftPadding: Theme.spacing12; rightPadding: Theme.spacing12
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.ListItem
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        color: control.down || control.selected ? Theme.surfaceHover : control.hovered ? Theme.surfaceRaised : Theme.surface
        border.color: control.activeFocus ? Theme.accent : Theme.transparent
        border.width: Theme.focusWidth
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Theme.hairline; color: Theme.border }
        Behavior on color { ColorAnimation { duration: Theme.fast; easing.type: Theme.ease } }
    }
}
