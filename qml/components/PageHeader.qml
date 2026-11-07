import QtQuick
import QtQuick.Layouts
import ".."
ColumnLayout {
    property string title: ""
    property string description: ""
    spacing: Theme.spacing8
    UiText { text: parent.title; font.pixelSize: Theme.title; font.weight: Theme.semibold; Layout.fillWidth: true }
    UiText { text: parent.description; color: Theme.textSecondary; Layout.fillWidth: true; visible: text !== "" }
}
