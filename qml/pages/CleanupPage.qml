import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
// Storage & caches, AI history and old logs (PLAN.md §9). Read-only: the scan
// measures sizes from metadata; selections live in C++ models; nothing is removed.
PageFrame {
    id: page
    required property var app
    readonly property var cleanup: app.scanner.cleanup
    readonly property var rules: cleanup.rules
    readonly property var history: cleanup.history
    readonly property var logs: cleanup.logs
    readonly property var ages: [0, 7, 30, 90, 180]
    readonly property var ageLabels: [qsTr("Any age"), qsTr("Older than 7 days"), qsTr("Older than 30 days"), qsTr("Older than 90 days"), qsTr("Older than 180 days")]
    readonly property var sizes: [0, 1, 10, 100]
    readonly property var sizeLabels: [qsTr("Any size"), qsTr("1 MiB or more"), qsTr("10 MiB or more"), qsTr("100 MiB or more")]
    readonly property var logGroups: ["", "windows", "apps", "zeroday"]
    compact: app.width < Theme.compact
    function applyHistoryFilter() {
        history.setFilter("", historyApp.currentIndex > 0 ? history.apps[historyApp.currentIndex - 1] : "",
                          ages[historyAge.currentIndex], sizes[historySize.currentIndex], historySearch.text)
    }
    function applyLogFilter() {
        logs.setFilter(logGroups[logGroup.currentIndex], logApp.currentIndex > 0 ? logs.apps[logApp.currentIndex - 1] : "",
                       ages[logAge.currentIndex], sizes[logSize.currentIndex], logSearch.text)
    }
    PageHeader {
        title: qsTr("Storage & caches")
        description: qsTr("Measure caches, AI chat history and old logs from a reviewed rule list. Only names, sizes and dates are read; files are not opened, and nothing is removed here.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Scan"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("Rule catalog version %1 with %2 rules. Caches of apps that are open are included; files they have open are skipped when cleaning.").arg(page.cleanup.catalogVersion).arg(page.cleanup.ruleCount)
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        InlineBanner {
            visible: page.cleanup.catalogIssues.length > 0; Layout.fillWidth: true; kind: "danger"
            text: qsTr("The rule catalog failed validation, so scanning is disabled: %1").arg(page.cleanup.catalogIssues.slice(0, 3).join("; "))
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "startCleanup"; visible: !page.cleanup.busy
                text: qsTr("Scan"); iconName: "play"; variant: "primary"
                enabled: page.app.storageReady && page.cleanup.catalogIssues.length === 0
                onClicked: if (!page.cleanup.start()) page.app.notify(page.cleanup.status)
            }
            AppButton { visible: page.cleanup.busy; text: qsTr("Stop"); iconName: "square"; onClicked: page.cleanup.cancel() }
            UiText { text: page.cleanup.status; color: Theme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        ProgressBar { visible: page.cleanup.busy; indeterminate: true; Layout.fillWidth: true; Accessible.name: qsTr("Storage and cache scan progress") }
        UiText {
            visible: !page.app.scanner.elevation.elevated
            text: qsTr("Limited mode: Windows log folders that need administrator rights are listed as \"Needs administrator\".")
            color: Theme.warning; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    EmptyState {
        visible: !page.cleanup.hasResult && !page.cleanup.busy
        Layout.fillWidth: true; iconName: "trash-2"
        title: qsTr("Nothing measured yet")
        description: qsTr("Select Scan to measure the folders in the rule list. Results stay until you close the app and are not saved.")
    }
    ColumnLayout {
        id: results
        objectName: "cleanupResults"
        property int view: 0
        visible: page.cleanup.hasResult
        Layout.fillWidth: true; spacing: Theme.spacing24
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
            columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Caches measured"); iconName: "hard-drive"; value: Format.bytes(page.rules.measuredBytes); subtext: qsTr("As of %1").arg(page.cleanup.asOf) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Selected caches"); iconName: "check"; value: Format.bytes(page.rules.selectedBytes); subtext: qsTr("%1 rules").arg(Format.count(page.rules.selectedCount)) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("AI history"); iconName: "clock"; value: Format.bytes(page.history.totalBytes); subtext: qsTr("%1 files").arg(Format.count(page.history.totalCount)) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Logs"); iconName: "file-text"; value: Format.bytes(page.logs.totalBytes); subtext: qsTr("%1 files").arg(Format.count(page.logs.totalCount)) }
        }
        InlineBanner {
            objectName: "cleanupRunningApps"
            visible: Number(page.cleanup.summary.runningBytes || 0) > 0
            Layout.fillWidth: true; kind: "info"
            text: qsTr("%1 of these caches belongs to apps that are open (%2). They are included; files those apps have open are skipped and stay. Close the apps first to clean everything.")
                .arg(Format.bytes(page.cleanup.summary.runningBytes)).arg(page.cleanup.summary.runningApps || "")
        }
        InlineBanner {
            visible: (page.cleanup.summary.gaps || 0) > 0
            Layout.fillWidth: true; kind: "warning"
            text: qsTr("%1 rules were not fully measured. Their sizes are incomplete; they are not clean.")
                .arg(Format.count(page.cleanup.summary.gaps))
        }
        InlineBanner {
            objectName: "cleanupReportOnly"
            visible: Number(page.cleanup.summary.reportOnlyBytes || 0) > 0
            Layout.fillWidth: true; kind: "info"
            text: qsTr("%1 is in large items WinWarden doesn't remove itself, such as virtual disks, AI models and Windows Update files. Each one marked \"Report only\" below says how to free it safely.")
                .arg(Format.bytes(page.cleanup.summary.reportOnlyBytes))
        }
        SegmentedControl {
            objectName: "cleanupViews"
            currentIndex: results.view
            options: [qsTr("Storage & caches"), qsTr("AI history"), qsTr("Old logs")]
            onActivated: index => results.view = index
        }
        Panel {
            visible: results.view === 0
            Layout.fillWidth: true
            UiText { text: qsTr("Caches and temporary files"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("Caches and re-downloadable items are selected by default; re-downloading uses bandwidth. Report-only items are large but unsafe to remove here, so only guidance is shown.")
                color: Theme.textSecondary; Layout.fillWidth: true
            }
            AppButton { text: qsTr("Clear selection"); iconName: "x"; size: "sm"; enabled: page.rules.selectedCount > 0; onClicked: page.rules.clearSelection() }
            ListView {
                id: ruleList; objectName: "cleanupRules"
                clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing12
                ScrollBar.vertical: AppScrollBar {}
                model: page.rules
                delegate: CleanupRuleRow { app: page.app; rulesModel: page.rules; width: ruleList.width - Theme.spacing16 }
            }
        }
        Panel {
            visible: results.view === 1
            Layout.fillWidth: true
            UiText { text: qsTr("AI chat and session history (%1 shown, %2)").arg(Format.count(page.history.shownCount)).arg(Format.bytes(page.history.shownBytes)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("Each session file is listed by name, folder, size and date. Contents are never read or shown, and nothing is selected for you.")
                color: Theme.textSecondary; Layout.fillWidth: true
            }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 4
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: historyApp; Layout.fillWidth: true; model: [qsTr("All apps")].concat(page.history.apps); currentIndex: 0; onActivated: page.applyHistoryFilter() }
                AppComboBox { id: historyAge; Layout.fillWidth: true; model: page.ageLabels; currentIndex: 0; onActivated: page.applyHistoryFilter() }
                AppComboBox { id: historySize; Layout.fillWidth: true; model: page.sizeLabels; currentIndex: 0; onActivated: page.applyHistoryFilter() }
                SearchField { id: historySearch; objectName: "historySearch"; label: qsTr("Name or folder contains"); Layout.fillWidth: true; onTextChanged: page.applyHistoryFilter() }
            }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton { text: qsTr("Select all shown"); iconName: "check"; size: "sm"; enabled: page.history.shownCount > 0; onClicked: page.app.notify(qsTr("%1 files selected").arg(page.history.selectAllShown())) }
                AppButton { text: qsTr("Clear selection"); iconName: "x"; size: "sm"; enabled: page.history.selectedCount > 0; onClicked: page.history.clearSelection() }
                UiText { text: qsTr("Selected: %1 files, %2").arg(Format.count(page.history.selectedCount)).arg(Format.bytes(page.history.selectedBytes)); color: Theme.textSecondary }
            }
            UiText { visible: (page.cleanup.summary.historyTruncated || 0) > 0; text: qsTr("%1 more files were found but not listed (list limit).").arg(Format.count(page.cleanup.summary.historyTruncated)); color: Theme.warning; Layout.fillWidth: true }
            UiText { visible: historyList.count === 0; text: page.history.totalCount > 0 ? qsTr("No files match these filters.") : qsTr("No AI history files were found."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: historyList; objectName: "cleanupHistory"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing8
                ScrollBar.vertical: AppScrollBar {}
                model: page.history
                delegate: CleanupItemRow { app: page.app; itemsModel: page.history; controller: page.cleanup; width: historyList.width - Theme.spacing16 }
            }
        }
        Panel {
            visible: results.view === 2
            Layout.fillWidth: true
            UiText { text: qsTr("Old logs (%1 shown, %2)").arg(Format.count(page.logs.shownCount)).arg(Format.bytes(page.logs.shownBytes)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("Windows, app and WinWarden logs, by last modified time. Event logs are shown for information only. The log this app is writing is never selectable: %1").arg(page.cleanup.currentLog || qsTr("none"))
                color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
            }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 5
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: logGroup; Layout.fillWidth: true; model: [qsTr("All groups"), qsTr("Windows"), qsTr("Apps"), qsTr("WinWarden")]; currentIndex: 0; onActivated: page.applyLogFilter() }
                AppComboBox { id: logApp; Layout.fillWidth: true; model: [qsTr("All apps")].concat(page.logs.apps); currentIndex: 0; onActivated: page.applyLogFilter() }
                AppComboBox { id: logAge; objectName: "logAge"; Layout.fillWidth: true; model: page.ageLabels; currentIndex: Math.max(0, page.ages.indexOf(page.logs.olderThanDays)); onActivated: page.applyLogFilter() }
                AppComboBox { id: logSize; Layout.fillWidth: true; model: page.sizeLabels; currentIndex: 0; onActivated: page.applyLogFilter() }
                SearchField { id: logSearch; label: qsTr("Path contains"); Layout.fillWidth: true; Layout.columnSpan: page.compact ? 2 : 1; onTextChanged: page.applyLogFilter() }
            }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton { text: qsTr("Select all shown"); iconName: "check"; size: "sm"; enabled: page.logs.shownCount > 0; onClicked: page.app.notify(qsTr("%1 files selected").arg(page.logs.selectAllShown())) }
                AppButton { text: qsTr("Clear selection"); iconName: "x"; size: "sm"; enabled: page.logs.selectedCount > 0; onClicked: page.logs.clearSelection() }
                UiText { text: qsTr("Selected: %1 files, %2").arg(Format.count(page.logs.selectedCount)).arg(Format.bytes(page.logs.selectedBytes)); color: Theme.textSecondary }
            }
            UiText { visible: (page.cleanup.summary.logsTruncated || 0) > 0; text: qsTr("%1 more files were found but not listed (list limit).").arg(Format.count(page.cleanup.summary.logsTruncated)); color: Theme.warning; Layout.fillWidth: true }
            UiText { visible: logList.count === 0; text: page.logs.totalCount > 0 ? qsTr("No logs match these filters.") : qsTr("No log files were found."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: logList; objectName: "cleanupLogs"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing8
                ScrollBar.vertical: AppScrollBar {}
                model: page.logs
                delegate: CleanupItemRow { app: page.app; itemsModel: page.logs; controller: page.cleanup; width: logList.width - Theme.spacing16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "removeCleanup"
                readonly property var sources: ["caches", "history", "logs"]
                readonly property int selected: results.view === 0 ? page.rules.selectedCount : results.view === 1 ? page.history.selectedCount : page.logs.selectedCount
                text: results.view === 0 ? qsTr("Clean selected caches…") : results.view === 1 ? qsTr("Remove selected history…") : qsTr("Remove selected logs…")
                iconName: "trash-2"
                enabled: selected > 0 && !page.cleanup.busy && page.app.scanner.removal.supported
                onClicked: page.app.requestRemoval(sources[results.view])
            }
            UiText { text: qsTr("A confirmation lists every item first; the Recycle Bin is the default. Caches lose only files old enough for their rule; settings, links and newer files stay. Files that open apps are using are skipped, and each file is checked again before it is touched."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    DockerPanel { objectName: "dockerPanel"; app: page.app; Layout.fillWidth: true }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
