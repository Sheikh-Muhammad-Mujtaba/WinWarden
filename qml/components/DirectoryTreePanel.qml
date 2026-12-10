import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format

Panel {
    id: root
    required property var app
    padding: Theme.spacing16

    RowLayout {
        Layout.fillWidth: true
        UiText { text: qsTr("Folders"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        AppButton {
            text: qsTr("Show all files"); size: "sm"; variant: "ghost"
            enabled: root.app.scanner.ui.files.query !== ""
            onClicked: root.app.scanner.ui.files.query = ""
        }
    }
    UiText {
        Layout.fillWidth: true
        text: qsTr("Expand folders, then select one to filter the bounded file preview.")
        color: Theme.textSecondary
    }
    TreeView {
        id: tree
        objectName: "directoryTree"
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.shortTableHeight
        model: root.app.scanner.ui.directories
        clip: true
        ScrollBar.vertical: AppScrollBar {}
        delegate: TreeViewDelegate {
            id: row
            required property string name
            required property string path
            required property int fileCount
            width: tree.width
            implicitHeight: Theme.rowHeight
            text: qsTr("%1  ·  %2 files").arg(name).arg(fileCount)
            font.family: Theme.sans
            font.pixelSize: Theme.body
            Accessible.name: qsTr("%1, %2 files").arg(name).arg(fileCount)
            onClicked: root.app.scanner.ui.files.query = path
            background: Rectangle {
                color: row.highlighted ? Theme.selection : row.hovered ? Theme.surfaceHover : Theme.transparent
                radius: Theme.radiusSm
            }
            contentItem: UiText {
                text: row.text
                color: Theme.textPrimary
                leftPadding: row.indicator ? row.indicator.x + row.indicator.width + Theme.spacing8 : Theme.spacing8
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
            Hint { visible: row.hovered; text: Format.nativePath(row.path) }
        }
    }
}
