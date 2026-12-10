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
    leftPadding: Math.max(0, (implicitHeight - Theme.icon) / 2); rightPadding: leftPadding; topPadding: leftPadding; bottomPadding: leftPadding
    Accessible.name: label
    contentItem: AppIcon { name: control.loading ? "loader-circle" : control.iconName; color: control.contentColor }
}
