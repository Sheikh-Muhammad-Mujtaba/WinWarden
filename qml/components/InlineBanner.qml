import QtQuick
import QtQuick.Layouts
import ".."
Panel {
    id: root
    property string text: ""
    property string kind: "info"
    padding: Theme.spacing12
    RowLayout { Layout.fillWidth: true; spacing: Theme.spacing12
        AppIcon { name: root.kind === "danger" || root.kind === "warning" ? "triangle-alert" : root.kind === "success" ? "circle-check" : "info"; color: Theme.semantic(root.kind) }
        UiText { text: root.text; color: Theme.semantic(root.kind); Layout.fillWidth: true; Accessible.role: Accessible.AlertMessage }
    }
}
