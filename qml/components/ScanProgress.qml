import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
ColumnLayout {
    id: root
    property string label: ""
    property real fraction: -1
    property string eta: ""
    property bool paused: false
    spacing: Theme.spacing8
    RowLayout { Layout.fillWidth: true
        UiText { text: root.label; Layout.fillWidth: true; font.weight: Theme.medium }
        UiText { text: root.fraction < 0 ? qsTr("Total unknown") : Math.round(root.fraction * 100) + "%"; color: Theme.textSecondary; font.pixelSize: Theme.caption }
    }
    ProgressBar {
        id: bar
        Layout.fillWidth: true
        implicitHeight: Theme.progressHeight
        indeterminate: root.fraction < 0
        value: Math.max(0, root.fraction)
        Accessible.name: root.label
        background: Rectangle { radius: Theme.radiusSm; color: Theme.border }
        contentItem: Item {
            clip: true
            Rectangle {
                id: fill
                width: bar.indeterminate ? parent.width / Theme.wideColumns : parent.width * bar.visualPosition
                height: parent.height; radius: Theme.radiusSm
                color: root.paused ? Theme.warning : Theme.accent
                SequentialAnimation on x {
                    running: bar.indeterminate && !root.paused && !Theme.reducedMotion; loops: Animation.Infinite
                    NumberAnimation { from: -fill.width; to: bar.width; duration: Theme.slow * Theme.wideColumns; easing.type: Theme.ease }
                }
            }
        }
    }
    UiText { visible: root.eta !== ""; text: root.eta; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
}
