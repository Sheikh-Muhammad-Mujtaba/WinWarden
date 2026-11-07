import QtQuick
import QtQuick.Window
import ".."
import "Icons.js" as Icons
Item {
    id: root
    property string name: "info"
    property color color: Theme.textSecondary
    implicitWidth: Theme.icon
    implicitHeight: Theme.icon
    Accessible.ignored: true
    Image {
    anchors.fill: parent
    fillMode: Image.PreserveAspectFit
    sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
    sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
    // SVG geometry is preserved; Qt rasterizes at the actual display scale.
    source: "data:image/svg+xml," + encodeURIComponent((Icons.svg[root.name] || Icons.svg.info).replace('stroke="currentColor"', 'stroke="' + root.color + '"').replace('stroke-width="2"', 'stroke-width="' + Theme.iconStroke + '"'))
    }
}
