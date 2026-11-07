import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Pane {
    id: root
    default property alias contents: body.data
    property alias spacing: body.spacing
    padding: Theme.spacing24
    implicitHeight: body.implicitHeight + topPadding + bottomPadding
    contentItem: ColumnLayout { id: body; spacing: Theme.spacing16 }
    background: Rectangle { radius: Theme.radiusMd; color: Theme.surface; border.color: Theme.border }
}
