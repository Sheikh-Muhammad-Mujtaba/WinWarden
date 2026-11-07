import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Pane {
    id: root
    default property alias contents: body.data
    spacing: Theme.spacing16
    padding: Theme.spacing24
    implicitHeight: body.implicitHeight + topPadding + bottomPadding
    contentItem: ColumnLayout { id: body; spacing: root.spacing }
    background: Rectangle { radius: Theme.radiusMd; color: Theme.surface; border.color: Theme.border }
}
