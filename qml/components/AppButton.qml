import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Button {
    id: control
    property string variant: "secondary"
    property string size: "md"
    property string iconName: ""
    property string tip: ""
    property bool loading: false
    readonly property color contentColor: !enabled ? Theme.textMuted : variant === "primary" ? Theme.primaryContent : variant === "danger" ? Theme.danger : Theme.textPrimary
    palette.buttonText: contentColor
    palette.text: contentColor
    implicitHeight: size === "sm" ? Theme.buttonSm : size === "lg" ? Theme.buttonLg : Theme.buttonMd
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    leftPadding: Theme.spacing12; rightPadding: Theme.spacing12
    topPadding: Theme.spacing8; bottomPadding: Theme.spacing8
    font.family: Theme.sans; font.pixelSize: Theme.label; font.weight: Theme.medium
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: text
    Accessible.description: tip
    Accessible.role: Accessible.Button
    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    // Icon and label stay together in the middle of the button, whatever its width.
    contentItem: Item {
        readonly property bool hasIcon: control.iconName !== "" || control.loading
        readonly property real groupWidth: Math.min(width, (hasIcon ? Theme.icon + (caption.text !== "" ? Theme.spacing8 : 0) : 0) + caption.implicitWidth)
        implicitWidth: (hasIcon ? Theme.icon + (caption.text !== "" ? Theme.spacing8 : 0) : 0) + caption.implicitWidth
        implicitHeight: Math.max(hasIcon ? Theme.icon : 0, caption.implicitHeight)
        AppIcon {
            id: glyph
            visible: parent.hasIcon
            x: (parent.width - parent.groupWidth) / 2
            anchors.verticalCenter: parent.verticalCenter
            name: control.loading ? "loader-circle" : control.iconName; color: control.contentColor
        }
        UiText {
            id: caption
            x: parent.hasIcon ? glyph.x + Theme.icon + (text !== "" ? Theme.spacing8 : 0) : (parent.width - parent.groupWidth) / 2
            width: Math.max(0, Math.min(implicitWidth, parent.width - (parent.hasIcon ? Theme.icon + Theme.spacing8 : 0)))
            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            text: control.text; font: control.font; color: control.contentColor; palette.text: control.contentColor
            elide: Text.ElideRight; wrapMode: Text.NoWrap
        }
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: !control.enabled ? Theme.surfaceRaised
             : control.variant === "primary" ? (control.down ? Theme.primaryPressed : control.hovered ? Theme.primaryHover : Theme.primary)
             : control.down ? Theme.surfaceHover : control.hovered || control.checked ? Theme.surfaceRaised
             : control.variant === "ghost" ? Theme.transparent : Theme.surface
        border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline
        border.color: control.activeFocus ? Theme.accent : control.variant === "danger" ? Theme.danger
                    : control.variant === "ghost" && !control.hovered && !control.checked ? Theme.transparent : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.fast; easing.type: Theme.ease } }
    }
    Hint { visible: control.tip !== "" && (hoverArea.hovered || control.activeFocus); text: control.tip }
    HoverHandler { id: hoverArea; enabled: true }
}
