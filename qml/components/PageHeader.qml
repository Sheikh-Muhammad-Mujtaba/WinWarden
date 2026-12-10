import QtQuick
import QtQuick.Layouts
import ".."
ColumnLayout {
    id: root
    property string title: ""
    property string description: ""
    spacing: Theme.spacing8
    UiText {
        text: root.title
        font.pixelSize: Theme.display
        font.weight: Theme.semibold
        lineHeight: 1.15
        Layout.fillWidth: true
    }
    UiText {
        text: root.description
        color: Theme.textSecondary
        Layout.fillWidth: true
        Layout.maximumWidth: 760
        visible: text !== ""
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: Theme.spacing8
        implicitHeight: Theme.hairline
        color: Theme.border
    }
}
