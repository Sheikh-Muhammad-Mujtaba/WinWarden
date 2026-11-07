import QtQuick
import ".."
Rectangle {
    implicitHeight: Theme.spacing16
    implicitWidth: Theme.spacing48
    radius: Theme.radiusSm
    color: Theme.border
    Accessible.name: qsTr("Loading")
    SequentialAnimation on opacity {
        running: visible && !Theme.reducedMotion
        loops: Animation.Infinite
        NumberAnimation { to: Theme.half; duration: Theme.slow; easing.type: Theme.ease }
        NumberAnimation { to: 1; duration: Theme.slow; easing.type: Theme.ease }
    }
}
