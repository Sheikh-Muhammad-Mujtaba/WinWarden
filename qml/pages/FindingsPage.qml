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
    readonly property var proxy: app.scanner.ui.findings
    property var selected: ({})
    // Findings ticked for "Mark selected as safe"; keyed by finding id.
    property var checkedEntries: ({})
    readonly property int checkedCount: Object.keys(checkedEntries).length
    function trustable(entry) {
        return !!entry.localFile && /^[a-f0-9]{64}$/.test(entry.sha256 || "") && !entry.trusted &&
            entry.verdict !== "known_malicious" && entry.tier !== "vuln-driver" && (entry.rule || "").indexOf("published-") !== 0
    }
    function toggleChecked(entry) {
        const next = Object.assign({}, checkedEntries)
        if (next[entry.id]) delete next[entry.id]; else next[entry.id] = entry
        checkedEntries = next
    }
    function refreshSelection() {
        if (!selected.id) return
        for (let i = 0; i < proxy.count; ++i) { const row = proxy.get(i); if (row.id === selected.id) { selected = row; return } }
        selected = ({})
    }
    Connections { target: page.proxy; function onChanged() { page.refreshSelection() } }
    PageHeader { title: qsTr("Findings"); description: qsTr("Current inventory and loaded report. Priorities guide review; evidence supports every finding."); Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        SearchField { Layout.fillWidth: true; label: qsTr("Search evidence, path, rule or hash"); text: page.proxy.query; onTextEdited: page.proxy.query = text }
        AppComboBox { label: qsTr("Sort findings"); model: [qsTr("Priority first"), qsTr("Path"), qsTr("Rule")]; onActivated: page.proxy.orderBy(["priority","path","rule"][currentIndex]); Layout.preferredWidth: Theme.statMin }
    }
    Flow {
        Layout.fillWidth: true; spacing: Theme.spacing8
        Repeater {
            model: [qsTr("All"), qsTr("Critical"), qsTr("High"), qsTr("Medium"), qsTr("Low"), qsTr("Info"), qsTr("Trusted")]
            AppButton {
                required property int index
                required property var modelData
                readonly property string filterValue: ["","Critical","High","Medium","Low","Info","Trusted"][index]
                text: modelData; size: "sm"; checked: page.proxy.severity === filterValue; variant: checked ? "primary" : "secondary"
                onClicked: page.proxy.severity = filterValue
            }
        }
        AppButton {
            visible: !!page.app.investigation.report.id
            text: qsTr("Loaded scan")
            size: "sm"
            checked: page.proxy.scanId === page.app.investigation.report.id
            variant: checked ? "primary" : "secondary"
            onClicked: page.proxy.scanId = checked ? "" : page.app.investigation.report.id
        }
        AppButton {
            visible: !!page.app.scanner.scanId && page.app.scanner.scanId !== page.app.investigation.report.id
            text: qsTr("Current scan")
            size: "sm"
            checked: page.proxy.scanId === page.app.scanner.scanId
            variant: checked ? "primary" : "secondary"
            onClicked: page.proxy.scanId = checked ? "" : page.app.scanner.scanId
        }
    }
    InlineBanner { Layout.fillWidth: true; visible: page.app.investigation.busy; text: page.app.investigation.status }
    RowLayout {
        Layout.fillWidth: true
        UiText { text: qsTr("%1 findings displayed").arg(Format.count(page.proxy.count)); color: Theme.textSecondary; Layout.fillWidth: true }
        AppButton { objectName: "markSelectedSafe"; visible: page.checkedCount > 0; text: qsTr("Mark %1 selected as safe").arg(page.checkedCount); iconName: "shield-check"; enabled: !page.app.busy; onClicked: { page.app.markSafe(Object.values(page.checkedEntries)); page.checkedEntries = ({}) } }
        AppButton { visible: page.checkedCount > 0; text: qsTr("Clear selection"); size: "sm"; variant: "ghost"; onClicked: page.checkedEntries = ({}) }
        AppButton { visible: page.app.investigation.busy; text: qsTr("Cancel check"); variant: "danger"; iconName: "square"; onClicked: page.app.investigation.cancel() }
        AppButton { text: qsTr("Export report"); iconName: "download"; enabled: !!page.app.investigation.report.id && !page.app.busy; onClicked: page.app.exportReport() }
    }
    GridLayout {
        Layout.fillWidth: true; columns: page.compact ? Theme.singleColumn : Theme.compactColumns
        columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
        Panel {
            padding: Theme.spacing8
            Layout.fillWidth: true; Layout.preferredWidth: Theme.commandWidth; Layout.alignment: Qt.AlignTop
            ListView {
                id: findings; objectName: "findingsTable"
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight
                model: page.proxy; reuseItems: true; clip: true
                ScrollBar.vertical: AppScrollBar {}
                add: Transition { NumberAnimation { property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base } }
            delegate: DataRow {
                    id: row
                    required property var entry
                    required property int index
                    width: findings.width
                    implicitHeight: Math.max(Theme.rowHeight, rowBody.implicitHeight + Theme.spacing24)
                    selected: page.selected.id === entry.id
                    Accessible.name: entry.severity + ", " + entry.rule + ", " + entry.path
                    onClicked: { page.selected = entry; findings.currentIndex = index }
                    contentItem: ColumnLayout {
                        id: rowBody; spacing: Theme.spacing8
                        RowLayout { Layout.fillWidth: true
                            AppCheckBox {
                                objectName: "selectFinding"
                                visible: page.trustable(row.entry)
                                text: ""
                                checked: !!page.checkedEntries[row.entry.id]
                                Accessible.name: checked ? qsTr("Deselect finding") : qsTr("Select finding to mark as safe")
                                onToggled: page.toggleChecked(row.entry)
                            }
                            Badge { text: row.entry.severity === "Trusted" ? qsTr("Trusted") : row.entry.severity; kind: row.entry.severity === "Trusted" ? "success" : row.entry.severity }
                            UiText { text: row.entry.rule || qsTr("Indicator match"); Layout.fillWidth: true; font.weight: Theme.medium; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                            UiText { text: qsTr("Ignored"); visible: !!row.entry.ignored; color: Theme.textMuted; font.pixelSize: Theme.caption }
                            AppIcon { name: "chevron-right" }
                        }
                        UiText { text: Format.nativePath(row.entry.path || ""); mono: true; color: Theme.textSecondary; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                    }
                }
                EmptyState { anchors.centerIn: parent; width: parent.width - Theme.spacing32; visible: findings.count === 0; iconName: "shield"; title: qsTr("No findings in this view"); description: page.proxy.query || page.proxy.severity ? qsTr("Try clearing the filters.") : qsTr("Run an inventory or local check, or open a saved report from History. No findings does not certify a device as clean.") }
                Keys.onReturnPressed: page.selected = page.proxy.get(currentIndex)
            }
        }
        FindingDetail { visible: !!page.selected.id; Layout.fillWidth: true; Layout.preferredWidth: Theme.detailWidth; Layout.alignment: Qt.AlignTop; app: page.app; entry: page.selected; onDismissed: page.selected = ({}) }
    }
    CoveragePanel { Layout.fillWidth: true; report: page.app.investigation.report }
    UiText { text: qsTr("High: published malicious content match. Medium: evidence needs review. Info: name-only rule on a Microsoft-signed Windows file. Trusted: content you marked safe. No rules currently assign Critical or Low."); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
