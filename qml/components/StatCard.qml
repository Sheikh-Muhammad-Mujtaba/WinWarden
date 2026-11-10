import QtQuick
import QtQuick.Layouts
import ".."
Panel {
    id: root
    property string iconName: "files"
    property string label: ""
    property string value: "—"
    property string subtext: ""
    property bool loading: false
    padding: Theme.cardPadding - Theme.spacing4
    RowLayout {
        Layout.fillWidth: true
        UiText { text: root.label; color: Theme.textSecondary; font.pixelSize: Theme.label; Layout.fillWidth: true }
        AppIcon { name: root.iconName; color: Theme.accent }
    }
    UiText { visible: !root.loading; text: root.value; font.pixelSize: Theme.stat; font.weight: Theme.medium; font.features: { "tnum": 1 }; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
    Skeleton { visible: root.loading; Layout.fillWidth: true; implicitHeight: Theme.stat }
    UiText { text: root.subtext; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
}
