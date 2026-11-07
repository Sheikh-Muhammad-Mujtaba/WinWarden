import QtQuick
import QtQuick.Layouts
import ".."
RowLayout {
    id: root
    property var options: []
    property int currentIndex: 0
    signal activated(int index)
    spacing: Theme.spacing4
    Repeater {
        model: root.options
        AppButton {
            required property int index
            required property var modelData
            text: String(modelData); size: "sm"; checked: root.currentIndex === index
            variant: checked ? "primary" : "ghost"
            onClicked: { root.currentIndex = index; root.activated(index) }
        }
    }
}
