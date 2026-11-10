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
    readonly property var rows: app.investigation.history.filter(row => JSON.stringify(row).toLowerCase().includes(query.toLowerCase()))
    PageHeader { title: qsTr("History"); description: qsTr("Open saved reports, check hash history and manage retained scan metadata."); Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        SearchField { Layout.fillWidth: true; label: qsTr("Search saved scans"); onTextEdited: page.query = text }
        AppButton { text: qsTr("Refresh"); iconName: "refresh-cw"; enabled: !page.app.busy; onClicked: page.app.investigation.reloadHistory() }
    }
    InlineBanner { Layout.fillWidth: true; text: page.app.investigation.status }
    Panel {
        Layout.fillWidth: true; padding: Theme.spacing16
        ListView {
            id: history; Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight; clip: true; model: page.rows; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            add: Transition { NumberAnimation { property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base } }
            delegate: DataRow {
                id: row
                required property var modelData
                width: history.width; implicitHeight: body.implicitHeight + Theme.spacing24
                Accessible.name: Format.moduleName(modelData.configuration) + ", " + modelData.state
                onClicked: { page.app.investigation.loadScan(modelData.id); page.app.openPage("FindingsPage") }
                contentItem: ColumnLayout {
                    id: body; spacing: Theme.spacing8
                    RowLayout {
                        Layout.fillWidth: true
                        UiText { text: Format.moduleName(row.modelData.configuration); Layout.fillWidth: true; font.weight: Theme.medium; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                        Badge { text: row.modelData.state; kind: row.modelData.state === "completed" ? "success" : "warning" }
                        AppButton { text: qsTr("Open"); size: "sm"; enabled: !page.app.busy; onClicked: { page.app.investigation.loadScan(row.modelData.id); page.app.openPage("FindingsPage") } }
                        IconButton { iconName: "trash-2"; label: qsTr("Forget this scan’s metadata"); enabled: !page.app.busy; onClicked: page.app.forgetScan(row.modelData.id) }
                    }
                    UiText { text: qsTr("%1 · %2 findings").arg(Format.date(row.modelData.started)).arg(row.modelData.findings); color: Theme.textSecondary; Layout.fillWidth: true }
                }
            }
            EmptyState { anchors.centerIn: parent; width: parent.width - Theme.spacing48; visible: history.count === 0; iconName: "clock"; title: qsTr("No saved scans in this view"); description: qsTr("Finished and cancelled checks appear here. Try a different search or start a scan.") }
        }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Content history"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            SearchField { id: hash; Layout.fillWidth: true; label: qsTr("Enter a complete SHA-256 hash"); maximumLength: 64; text: page.app.investigation.contentHistory.sha256 || ""; font.family: Theme.monoFamily; onAccepted: if (lookup.enabled) lookup.clicked() }
            AppButton { id: lookup; text: qsTr("Look up"); iconName: "hash"; enabled: /^[0-9a-fA-F]{64}$/.test(hash.text) && !page.app.busy; onClicked: page.app.investigation.lookupHash(hash.text) }
        }
        UiText { text: qsTr("Seen before means identical content was observed. It is not a benign verdict."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        UiText { visible: !!page.app.investigation.contentHistory.sha256; text: qsTr("%1 observations · first %2 · last %3").arg(page.app.investigation.contentHistory.observations || 0).arg(Format.date(page.app.investigation.contentHistory.firstSeen)).arg(Format.date(page.app.investigation.contentHistory.lastSeen)); Layout.fillWidth: true }
        Repeater {
            model: page.app.investigation.contentHistory.recent || []
            ColumnLayout {
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: Format.nativePath(modelData.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                UiText { text: [Format.date(modelData.observed),modelData.rule,modelData.verdict,modelData.explanation].filter(Boolean).join(" · "); color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            }
        }
    }
    Item { implicitHeight: Theme.spacing24 }
}
