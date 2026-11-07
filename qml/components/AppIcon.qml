import QtQuick
import QtQuick.Shapes
import ".."
import "Icons.js" as Icons
Item {
    id: root
    property string name: "info"
    property color color: Theme.textSecondary
    implicitWidth: Theme.icon
    implicitHeight: Theme.icon
    Accessible.ignored: true
    Shape {
        width: Theme.iconViewBox; height: Theme.iconViewBox
        scale: root.width / Theme.iconViewBox
        transformOrigin: Item.TopLeft
        ShapePath {
            strokeColor: root.color
            strokeWidth: Theme.iconStroke
            fillColor: Theme.transparent
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: Icons.paths[root.name] || Icons.paths["info"] }
        }
    }
}
