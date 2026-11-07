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
    readonly property var scan: app.scanner
    PageHeader { Layout.fillWidth: true; title: qsTr("Overview"); description: qsTr("Choose a target. Collect evidence. Review what was actually checked.") }
    GridLayout {
        Layout.fillWidth: true
        columns: page.compact ? Theme.compactColumns : Theme.wideColumns
        columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Files discovered"); iconName: "files"; value: Format.count(page.scan.discovered); loading: page.scan.running && !page.scan.discovered; subtext: page.scan.scanId ? qsTr("%1 processed · %2 skipped · %3 failed").arg(Format.count(page.scan.completed)).arg(Format.count(page.scan.skipped)).arg(Format.count(page.scan.failed)) : qsTr("Ready for your first inventory") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Content hashed"); iconName: "hash"; value: Format.count(page.scan.hashed); loading: page.scan.running && !page.scan.discovered; subtext: qsTr("%1 read · SHA-256").arg(Format.bytes(page.scan.bytesRead)) }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; Layout.columnSpan: page.compact ? Theme.compactColumns : Theme.singleColumn; label: qsTr("Findings in this inventory"); iconName: "shield"; value: Format.count(page.scan.findingCount); subtext: page.scan.scanId ? qsTr("Review evidence before taking action") : qsTr("No inventory has run yet") }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Scan setup"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        DrivePicker { Layout.fillWidth: true; drives: page.app.investigation.drives; busy: page.app.investigation.drivesBusy; available: !page.app.busy; onRefresh: page.app.investigation.refreshDrives(); onSelected: path => page.scan.setDriveRoot(path) }
        RowLayout {
            visible: page.scan.selectedRoot !== ""; Layout.fillWidth: true
            AppIcon { name: "folder"; color: Theme.accent }
            UiText { text: page.scan.selectedRoot; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            IconButton { iconName: "x"; label: qsTr("Clear scan target"); enabled: !page.app.busy; onClicked: page.scan.setRootFromUrl("") }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { text: qsTr("Choose folder"); iconName: "folder"; enabled: !page.app.busy; onClicked: page.app.chooseFolder() }
            AppButton { id: startInventory; objectName: "startInventory"; text: qsTr("Start inventory"); iconName: "play"; variant: "primary"; enabled: page.app.storageReady && !page.app.busy && page.scan.selectedRoot !== ""; tip: !page.app.storageReady ? qsTr("Local storage is unavailable") : !page.scan.selectedRoot ? qsTr("Choose a folder or drive first") : page.app.busy ? qsTr("Wait for the current operation to finish") : qsTr("Inventory and hash the selected target"); onClicked: page.scan.startScan() }
            Item { Layout.fillWidth: true }
            HoverHandler { id: actionHover }
            Hint { visible: !startInventory.enabled && actionHover.hovered && actionHover.point.position.x >= startInventory.x && actionHover.point.position.x <= startInventory.x + startInventory.width; text: startInventory.tip; x: startInventory.x; y: startInventory.height }
        }
        UiText { visible: !page.scan.selectedRoot && !page.scan.running; text: qsTr("Choose a folder or drive to enable Start inventory."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        RowLayout { Layout.fillWidth: true; spacing: Theme.spacing8
            AppIcon { name: "shield-check"; color: Theme.textMuted; implicitWidth: Theme.iconSm; implicitHeight: Theme.iconSm }
            UiText { text: qsTr("Scans are read-only. File actions always need your confirmation."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    Panel {
        visible: page.scan.running || page.scan.scanId !== ""; Layout.fillWidth: true
        ScanProgress { Layout.fillWidth: true; visible: page.scan.running; label: page.scan.paused ? qsTr("Inventory paused") : qsTr("Discovering and hashing"); paused: page.scan.paused; eta: qsTr("Percentage and ETA are unavailable while the target is being enumerated.") }
        UiText { text: page.scan.status; Layout.fillWidth: true; font.weight: Theme.medium }
        UiText { text: qsTr("%1 elapsed · %2 files/s average · %3 read").arg(Format.duration(page.scan.elapsedSeconds)).arg(Number(page.scan.filesPerSecond).toFixed(1)).arg(Format.bytes(page.scan.bytesRead)); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: page.scan.currentPath; mono: true; visible: text !== ""; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; HoverHandler { id: currentHover } Hint { text: page.scan.currentPath; visible: currentHover.hovered } }
        RowLayout { visible: page.scan.running; spacing: Theme.spacing8
            AppButton { text: page.scan.paused ? qsTr("Resume") : qsTr("Pause"); iconName: page.scan.paused ? "play" : "pause"; tip: qsTr("Pause takes effect at the next file-read boundary"); onClicked: page.scan.setPaused(!page.scan.paused) }
            AppButton { text: qsTr("Cancel scan"); iconName: "square"; variant: "danger"; onClicked: page.scan.cancelScan() }
        }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Additional checks"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Inspect persistence, browser artifacts and running software using the installed offline indicators."); color: Theme.textSecondary; Layout.fillWidth: true }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { text: qsTr("Windows registry"); iconName: "settings"; enabled: page.app.canCollect; onClicked: page.app.runCheck("registry") }
            AppButton { text: qsTr("Browser artifacts"); iconName: "globe"; enabled: page.app.canCollect; onClicked: page.app.runCheck("browser") }
            AppButton { text: qsTr("Processes & modules"); iconName: "activity"; enabled: page.app.canCollect; onClicked: page.app.runCheck("host") }
            AppButton { text: qsTr("YARA patterns"); iconName: "shield"; enabled: page.app.canCollect && page.app.investigation.patternsAvailable && page.scan.selectedRoot !== ""; tip: qsTr("Requires the optional pattern engine and a selected local target"); onClicked: page.app.runCheck("patterns") }
        }
    }
    FileTable { Layout.fillWidth: true; app: page.app; preview: true }
    UiText { objectName: "footer"; text: qsTr("Evidence stays on this device. A hash match identifies content, not whether it executed."); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
