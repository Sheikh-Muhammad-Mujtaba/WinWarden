import QtQuick
import QtQuick.Controls
import ".."

CheckBox {
    id: control
    implicitHeight: Theme.buttonMd
    spacing: Theme.spacing12
    font.family: Theme.sans
    font.pixelSize: Theme.body
    hoverEnabled: true
    Accessible.name: text

    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }

    indicator: Rectangle {
        implicitWidth: Theme.spacing24
        implicitHeight: Theme.spacing24
        x: control.leftPadding
        y: (control.height - height) / 2
        radius: Theme.radiusSm
        color: control.checked ? Theme.primary : Theme.surface
        border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline
        border.color: control.activeFocus ? Theme.accent : control.checked ? Theme.primary : Theme.borderStrong

        AppIcon {
            anchors.centerIn: parent
            implicitWidth: Theme.spacing16
            implicitHeight: Theme.spacing16
            name: "check"
            color: Theme.primaryContent
            visible: control.checked
        }
    }

    contentItem: UiText {
        text: control.text
        leftPadding: control.indicator.width + control.spacing
        verticalAlignment: Text.AlignVCenter
        color: control.enabled ? Theme.textPrimary : Theme.textMuted
    }
}
