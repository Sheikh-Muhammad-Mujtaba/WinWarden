import QtQuick
import QtQuick.Controls
import ".."
Switch {
    id: control
    implicitHeight: Theme.buttonMd
    spacing: Theme.spacing12
    font.family: Theme.sans; font.pixelSize: Theme.body
    hoverEnabled: true
    Accessible.name: text
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    indicator: Rectangle {
        implicitWidth: Theme.spacing48; implicitHeight: Theme.spacing24
        x: control.leftPadding; y: (control.height - height) / 2
        radius: Theme.radiusLg
        color: control.checked ? Theme.primary : Theme.surfaceRaised
        border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline
        border.color: control.activeFocus ? Theme.accent : Theme.borderStrong
        Rectangle {
            x: control.checked ? parent.width - width - Theme.spacing4 : Theme.spacing4
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.spacing16; height: width; radius: Theme.radiusMd
            color: control.checked ? Theme.primaryContent : Theme.textSecondary
            Behavior on x { NumberAnimation { duration: Theme.fast; easing.type: Theme.ease } }
        }
    }
    contentItem: UiText { text: control.text; leftPadding: control.indicator.width + control.spacing; verticalAlignment: Text.AlignVCenter; color: control.enabled ? Theme.textPrimary : Theme.textMuted }
}
