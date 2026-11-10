import QtQuick
import QtQuick.Controls
import ".."
// Round title bar button (minimize / maximize-restore / close) in the Adwaita style.
Button {
    id: control
    property string iconName: ""
    property string label: ""
    property bool danger: false
    // The native hit test owns the maximize button, so its hover state is pushed in from C++.
    property bool forcedHover: false
    property bool forcedDown: false
    readonly property bool lit: hovered || forcedHover
    text: ""
    implicitWidth: Theme.windowButton; implicitHeight: Theme.windowButton
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: label
    Accessible.role: Accessible.Button
    HoverHandler { cursorShape: Qt.ArrowCursor }
    contentItem: AppIcon {
        name: control.iconName; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm
        color: control.danger && control.lit ? Theme.background : Theme.textPrimary
    }
    background: Rectangle {
        radius: width / 2
        color: control.danger && (control.lit || control.down) ? Theme.danger
             : control.down || control.forcedDown ? Theme.surfaceHover : control.lit ? Theme.surfaceRaised : Theme.transparent
        border.width: control.activeFocus ? Theme.focusWidth : 0
        border.color: Theme.accent
    }
    ToolTip.visible: (hovered || activeFocus) && label !== ""
    ToolTip.delay: Theme.tooltipDelay
    ToolTip.text: label
}
