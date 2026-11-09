import QtQuick
import ".."
// A thin bar showing a share between 0 and 1. The number is always given as text nearby.
Rectangle {
    id: root
    property real value: 0
    implicitHeight: Theme.progressHeight
    radius: Theme.radiusSm
    color: Theme.border
    Accessible.ignored: true
    Rectangle {
        width: parent.width * Math.max(0, Math.min(1, root.value))
        height: parent.height; radius: parent.radius
        color: Theme.accent
    }
}
