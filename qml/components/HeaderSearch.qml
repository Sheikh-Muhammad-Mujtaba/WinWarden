import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
// Looks like a search box; activating it (click, Enter, Space) opens the Ctrl+K command palette.
Button {
    id: control
    property bool showText: true
    implicitHeight: Theme.buttonSm
    implicitWidth: showText ? Theme.sidebar + Theme.spacing48 : Theme.buttonSm
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    leftPadding: Theme.spacing8; rightPadding: Theme.spacing8
    text: ""
    Accessible.name: qsTr("Search pages and commands")
    Accessible.description: qsTr("Opens the command palette. Shortcut Ctrl+K")
    Accessible.role: Accessible.Button
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    contentItem: RowLayout {
        spacing: Theme.spacing8
        AppIcon { name: "search"; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm; Layout.alignment: Qt.AlignVCenter | (control.showText ? Qt.AlignLeft : Qt.AlignHCenter); Layout.fillWidth: !control.showText }
        UiText { visible: control.showText; text: qsTr("Search pages and actions"); color: Theme.textMuted; font.pixelSize: Theme.label; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
        Rectangle {
            visible: control.showText
            implicitWidth: hint.implicitWidth + Theme.spacing12; implicitHeight: hint.implicitHeight + Theme.spacing4
            radius: Theme.radiusSm; color: Theme.background; border.color: Theme.border
            UiText { id: hint; anchors.centerIn: parent; text: qsTr("Ctrl K"); mono: true; font.pixelSize: Theme.caption; color: Theme.textSecondary; wrapMode: Text.NoWrap }
        }
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: control.down ? Theme.surfaceHover : control.hovered ? Theme.surfaceRaised : Theme.background
        border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline
        border.color: control.activeFocus ? Theme.accent : control.hovered ? Theme.borderStrong : Theme.border
    }
}
