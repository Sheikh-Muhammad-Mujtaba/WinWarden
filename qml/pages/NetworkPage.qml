import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    property string query: ""
    readonly property var observations: app.investigation.report.module === "network" ? app.investigation.report.observations || [] : []
    readonly property var filtered: observations.filter(row => JSON.stringify(row).toLowerCase().includes(query.toLowerCase()))
    PageHeader { title: qsTr("Network"); description: qsTr("Passive local socket inventory, process attribution and offline indicator matches."); Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        AppButton { text: qsTr("Refresh snapshot"); iconName: "refresh-cw"; variant: "primary"; enabled: page.app.storageReady; loading: page.app.investigation.busy; onClicked: page.app.runCheck("network") }
        AppButton { text: qsTr("Import locations"); iconName: "upload"; enabled: !page.app.busy; onClicked: page.app.importGeo() }
        AppButton { visible: page.app.investigation.busy; text: qsTr("Cancel"); variant: "danger"; onClicked: page.app.investigation.cancel() }
        Item { Layout.fillWidth: true }
    }
    InlineBanner { Layout.fillWidth: true; text: page.app.investigation.status }
    Panel {
        Layout.fillWidth: true; padding: Theme.spacing16
        RowLayout {
            Layout.fillWidth: true
            UiText { text: qsTr("Observed connections and listeners"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            Badge { text: qsTr("%1 sockets").arg(page.observations.length); iconName: "globe" }
        }
        SearchField { Layout.fillWidth: true; label: qsTr("Filter process, PID, endpoint or protocol"); onTextEdited: page.query = text }
        UiText { text: qsTr("Process / PID → local endpoint → remote endpoint"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        ListView {
            id: sockets; Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight
            clip: true; model: page.filtered; reuseItems: true; ScrollBar.vertical: AppScrollBar {}
            add: Transition { NumberAnimation { property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base } }
            delegate: DataRow {
                id: row
                required property var modelData
                width: sockets.width; implicitHeight: body.implicitHeight + Theme.spacing24
                Accessible.name: (modelData.process || qsTr("Process unavailable")) + ", " + modelData.remote
                onClicked: page.app.scanner.ui.copyText([modelData.process,modelData.local,modelData.remote].filter(Boolean).join(" → "))
                contentItem: ColumnLayout {
                    id: body; spacing: Theme.spacing8
                    RowLayout { Layout.fillWidth: true
                        UiText { text: Format.nativePath(row.modelData.process || qsTr("Process path unavailable")) + " · PID " + row.modelData.pid; mono: true; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                        Badge { text: row.modelData.protocol + " · " + row.modelData.state; iconName: "activity" }
                    }
                    UiText { text: row.modelData.local + " → " + (row.modelData.remote || qsTr("No remote endpoint")); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText { text: row.modelData.visibility || ""; visible: text !== ""; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                }
            }
            EmptyState { anchors.centerIn: parent; width: parent.width - Theme.spacing48; visible: sockets.count === 0; iconName: "globe"; title: qsTr("No sockets in this view"); description: qsTr("Refresh a snapshot or clear the filter. An open port or connection alone is not a malicious finding.") }
        }
        UiText { text: qsTr("Click a row to copy its communication path. Socket snapshots do not reveal HTTPS URLs, request bodies, traffic volume or packet history."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    NetworkMap { Layout.fillWidth: true; investigation: page.app.investigation }
    CoveragePanel { Layout.fillWidth: true; report: page.app.investigation.report.module === "network" ? page.app.investigation.report : ({}) }
    Item { implicitHeight: Theme.spacing24 }
}
