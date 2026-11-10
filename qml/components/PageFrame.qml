import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
ScrollView {
    id: root
    objectName: "viewport"
    default property alias contents: body.data
    property bool compact: width < Theme.compact
    clip: true
    contentWidth: availableWidth
    rightPadding: Theme.spacing16
    ScrollBar.vertical: AppScrollBar {
        objectName: "pageScrollbar"
        parent: root
        x: root.width - width
        y: root.topPadding
        height: root.availableHeight
    }
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ColumnLayout {
        id: body; objectName: "pageContent"
        x: Math.max(0, (root.availableWidth - width) / 2)
        width: Math.min(root.availableWidth, Theme.contentMax)
        spacing: Theme.sectionGap
    }
}
