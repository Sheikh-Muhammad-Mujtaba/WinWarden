import QtQuick
import QtQuick.Layouts
import ".."
Panel {
    id: root
    property string iconName: "files"
    property string label: ""
    property string value: qsTr("Not available")
    property string subtext: ""
    property bool loading: false
    padding: Theme.cardPadding
    spacing: Theme.spacing8
    RowLayout {
        Layout.fillWidth: true
        UiText { text: root.label; color: Theme.textSecondary; font.pixelSize: Theme.label; font.weight: Theme.medium; Layout.fillWidth: true }
        Rectangle {
            implicitWidth: Theme.buttonSm; implicitHeight: Theme.buttonSm
            radius: Theme.radiusSm; color: Theme.accentSoft
            AppIcon { anchors.centerIn: parent; name: root.iconName; color: Theme.accent; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm }
        }
    }
    UiText { visible: !root.loading; text: root.value; font.pixelSize: Theme.stat; font.weight: Theme.semibold; font.features: { "tnum": 1 }; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
    Skeleton { visible: root.loading; Layout.fillWidth: true; implicitHeight: Theme.stat }
    UiText { text: root.subtext; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
}
