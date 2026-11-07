import QtQuick
import QtQuick.Layouts
import ".."
Rectangle {
    id: root
    property string text: ""
    property string kind: "info"
    property string iconName: kind === "Critical" || kind === "High" ? "shield" : kind === "Medium" || kind === "warning" ? "triangle-alert" : kind === "success" ? "circle-check" : "info"
    implicitWidth: row.implicitWidth + Theme.spacing16
    implicitHeight: row.implicitHeight + Theme.spacing8
    radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border
    RowLayout { id: row; anchors.centerIn: parent; spacing: Theme.spacing4
        AppIcon { name: root.iconName; color: Theme.semantic(root.kind); implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm }
        UiText { text: root.text; color: Theme.semantic(root.kind); font.pixelSize: Theme.caption; wrapMode: Text.NoWrap }
    }
}
