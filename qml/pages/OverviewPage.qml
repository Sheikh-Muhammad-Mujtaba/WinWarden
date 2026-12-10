import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
// Dashboard: a truthful summary of what has been checked, built only from saved results.
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    readonly property var scan: app.scanner
    readonly property var runner: app.scanner.jobs
    readonly property var history: app.investigation.history
    readonly property var last: history.length > 0 ? history[0] : null
    readonly property var quickProfiles: runner.profiles.filter(profile => profile.builtIn && profile.id !== "filesystem")
    function lastSummary() {
        if (!last) return qsTr("No scan has run yet. Start one below; nothing runs until you do.")
        const findings = Number(last.findings || 0)
        const state = last.state === "completed" ? qsTr("completed") : last.state === "partial" ? qsTr("finished with gaps")
                    : last.state === "cancelled" ? qsTr("was cancelled") : last.state === "interrupted" ? qsTr("was interrupted") : last.state
        return qsTr("Last scan %1 on %2 with %3 finding(s). %4")
            .arg(state).arg(Format.date(last.started)).arg(Format.count(findings))
            .arg(last.state === "completed" ? qsTr("Findings are prompts for review, not proof of compromise.")
                                            : qsTr("Some areas were not checked; see coverage in History."))
    }
    PageHeader { Layout.fillWidth: true; title: qsTr("Dashboard"); description: qsTr("Review saved evidence, coverage and checks currently in progress.") }
    Panel {
        objectName: "statusCard"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            Rectangle {
                implicitWidth: Theme.buttonLg; implicitHeight: Theme.buttonLg
                radius: Theme.radiusMd; color: Theme.accentSoft
                AppIcon { anchors.centerIn: parent; name: page.last ? "shield-check" : "scan-line"; color: Theme.accent; implicitWidth: Theme.iconLg; implicitHeight: Theme.iconLg }
            }
            ColumnLayout {
                Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: page.last ? qsTr("Latest saved scan") : qsTr("No saved scan yet"); font.pixelSize: Theme.label; font.weight: Theme.semibold; color: Theme.accent; Layout.fillWidth: true }
                UiText { text: page.lastSummary(); font.pixelSize: Theme.subtitle; Layout.fillWidth: true }
            }
        }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            Repeater {
                model: page.quickProfiles
                AppButton {
                    required property var modelData
                    objectName: "dashboard-" + modelData.id
                    text: qsTr("Start %1").arg(modelData.name.toLowerCase()); iconName: "play"
                    variant: modelData.id === "quick" ? "primary" : "secondary"
                    enabled: page.app.storageReady
                    onClicked: page.app.notify(page.runner.startProfile(modelData.id, "").message)
                }
            }
            AppButton { text: qsTr("Open scan center"); iconName: "chevron-right"; onClicked: page.app.openPage("ScanCenterPage") }
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
        columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Findings to review"); iconName: "shield"; value: page.last ? Format.count(page.last.findings) : qsTr("Not available"); subtext: page.last ? qsTr("In the last saved scan") : qsTr("No saved scan yet") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Saved scans"); iconName: "clock"; value: Format.count(page.history.length); subtext: qsTr("Kept on this device") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Trusted files"); iconName: "shield-check"; value: Format.count(page.app.investigation.trustedContent.length); subtext: qsTr("Marked safe by you") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Checks running"); iconName: "activity"; value: Format.count((page.runner.current.id ? 1 : 0) + page.runner.queued); subtext: page.runner.current.id ? page.runner.current.name : qsTr("Idle") }
    }
    ScanStatusPanel { Layout.fillWidth: true; app: page.app }
    JobsPanel { Layout.fillWidth: true; app: page.app; limit: 5 }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Recent scans"); font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; Layout.fillWidth: true }
        UiText { visible: page.history.length === 0; text: qsTr("Run a scan to build a local history of evidence and coverage."); color: Theme.textMuted; Layout.fillWidth: true }
        Repeater {
            model: page.history.slice(0, 5)
            RowLayout {
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing12
                Badge { text: modelData.state; kind: modelData.state === "completed" ? "success" : "warning" }
                UiText { text: Format.nativePath(Format.moduleName(modelData.configuration)); mono: true; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                UiText { text: qsTr("%1 · %2 finding(s)").arg(Format.date(modelData.started)).arg(Format.count(modelData.findings)); color: Theme.textSecondary; font.pixelSize: Theme.caption }
            }
        }
        AppButton { visible: page.history.length > 0; text: qsTr("Open history"); iconName: "clock"; size: "sm"; onClicked: page.app.openPage("HistoryPage") }
    }
    UiText { objectName: "footer"; text: qsTr("Evidence stays on this device. A hash match identifies content, not whether it executed."); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
