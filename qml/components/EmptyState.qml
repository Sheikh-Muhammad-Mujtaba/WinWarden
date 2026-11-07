import QtQuick
import QtQuick.Layouts
import ".."
ColumnLayout {
    id: root
    property string iconName: "files"
    property string title: ""
    property string description: ""
    property string actionText: ""
    signal activated()
    spacing: Theme.spacing12
    AppIcon { name: root.iconName; color: Theme.textMuted; implicitWidth: Theme.spacing32; implicitHeight: Theme.spacing32; Layout.alignment: Qt.AlignHCenter }
    UiText { text: root.title; font.pixelSize: Theme.subtitle; font.weight: Theme.medium; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true }
    UiText { text: root.description; color: Theme.textSecondary; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true }
    AppButton { visible: root.actionText !== ""; text: root.actionText; Layout.alignment: Qt.AlignHCenter; onClicked: root.activated() }
}
