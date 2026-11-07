import QtQuick
import QtQuick.Controls
import ".."
AppButton {
    id: control
    property string label: ""
    text: ""
    tip: label
    variant: "ghost"
    implicitWidth: implicitHeight
    Accessible.name: label
    contentItem: AppIcon { name: control.loading ? "loader-circle" : control.iconName; color: control.foreground }
}
