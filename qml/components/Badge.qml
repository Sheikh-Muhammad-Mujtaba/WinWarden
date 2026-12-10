import QtQuick
import ".."
// A small status chip: icon and one line of text. Sized from the text's own metrics (not a
// nested layout), so it never reports a zero width while a list or Flow places it.
Rectangle {
    id: root
    property string text: ""
    property string kind: "info"
    property string iconName: kind === "Critical" || kind === "High" ? "shield" : kind === "Medium" || kind === "warning" ? "triangle-alert" : kind === "success" ? "circle-check" : "info"
    implicitWidth: Theme.spacing8 + Theme.iconSm + Theme.spacing4 + label.implicitWidth + Theme.spacing8
    implicitHeight: Math.max(Theme.iconSm, label.implicitHeight) + Theme.spacing8
    width: implicitWidth
    height: implicitHeight
    radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    AppIcon {
        x: Theme.spacing8; anchors.verticalCenter: parent.verticalCenter
        name: root.iconName; color: Theme.semantic(root.kind); width: Theme.iconSm; height: Theme.iconSm
    }
    UiText {
        id: label
        x: Theme.spacing8 + Theme.iconSm + Theme.spacing4; anchors.verticalCenter: parent.verticalCenter
        text: root.text; color: Theme.semantic(root.kind); font.pixelSize: Theme.caption; wrapMode: Text.NoWrap
    }
}
