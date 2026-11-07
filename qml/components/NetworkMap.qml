import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Panel {
    id: root
    required property var investigation
    readonly property var points: investigation.report.module === "network" ? investigation.report.mapPoints || [] : []
    UiText { text: qsTr("Offline endpoint map"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
    UiText { text: root.investigation.geoStatus; color: Theme.textSecondary; Layout.fillWidth: true }
    Canvas {
        id: map; objectName: "networkMap"
        Layout.fillWidth: true; Layout.preferredHeight: Theme.mapHeight
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections { target: root; function onPointsChanged() { map.requestPaint() } }
        Connections { target: Theme; function onDarkChanged() { map.requestPaint() } }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset(); ctx.fillStyle = Theme.background; ctx.fillRect(0,0,width,height)
            ctx.fillStyle = Theme.border
            const land = root.investigation.landPolygons
            for (let p = 0; p < land.length; ++p) {
                const ring = land[p]; ctx.beginPath()
                for (let n = 0; n < ring.length; ++n) {
                    const x = (ring[n][0] + 180) / 360 * width, y = (90-ring[n][1]) / 180 * height
                    if (n === 0) ctx.moveTo(x,y); else ctx.lineTo(x,y)
                }
                ctx.closePath(); ctx.fill()
            }
            ctx.fillStyle = Theme.accent
            for (const point of root.points) {
                ctx.beginPath(); ctx.arc((point.longitude+180)/360*width,(90-point.latitude)/180*height,Theme.spacing4,0,Math.PI*2); ctx.fill()
            }
        }
        Accessible.name: qsTr("Approximate locations for %1 observed public endpoints; equivalent labels follow the map.").arg(root.points.length)
    }
    UiText { text: root.points.length ? qsTr("Approximate locations from your offline dataset. Private and unknown addresses are not placed on the map.") : qsTr("No mapped endpoints. Import a licensed offline location dataset, then refresh the snapshot."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    Repeater {
        model: root.points
        UiText { required property var modelData; text: (modelData.ip || "") + " · " + (modelData.label || "") + " · " + modelData.latitude + ", " + modelData.longitude; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    }
}
