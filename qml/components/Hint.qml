import QtQuick
import QtQuick.Controls
import ".."
ToolTip {
    id: tip
    delay: Theme.tooltipDelay
    padding: Theme.spacing8
    font.family: Theme.sans
    font.pixelSize: Theme.caption
    contentItem: UiText { text: tip.text; font.pixelSize: Theme.caption; width: Math.min(implicitWidth, Theme.detailWidth) }
    background: Rectangle { color: Theme.surfaceRaised; border.color: Theme.borderStrong; radius: Theme.radiusSm }
}
