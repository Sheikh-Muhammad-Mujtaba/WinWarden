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
    readonly property var health: app.scanner.maintenance
    readonly property var backup: app.scanner.backup
    property string backupTarget: backup.targets.length > 0 ? backup.targets[0].drive : ""
    property var backupDescription: ({})
    property string selectedDrive: health.drives.length > 0 ? health.drives[0] : ""
    property string repairDrive: health.drives.length > 0 ? health.drives[0] : ""
    property bool followLog: true
    readonly property var wizard: health.wizard
    function badgeKind(outcome) {
        return outcome === "no_problems_reported" || outcome === "repairs_reported" ? "success"
             : outcome === "problems_reported" || outcome === "not_repaired" ? "warning"
             : outcome === "failed" || outcome === "not_started" ? "danger" : "info"
    }
    function stepBadge(state) {
        return state === "done" ? "success" : state === "needs_attention" ? "warning" : "info"
    }
    function stepLabel(state) {
        return state === "ready" ? qsTr("Ready") : state === "running" ? qsTr("Running") : state === "done" ? qsTr("Done")
             : state === "needs_attention" ? qsTr("No result") : state === "skipped" ? qsTr("Skipped") : qsTr("Waiting")
    }
    function run(id, needsDrive) {
        const result = health.run(id, needsDrive ? selectedDrive : "")
        if (!result.ok) app.notify(result.message)
    }
    function runWizardStep() {
        if (wizard.currentIsRepair) { repairDialog.openFor(wizard.currentCommand, "", true); return }
        const result = health.wizardRunCheck()
        if (!result.ok) app.notify(result.message)
    }

    PageHeader {
        Layout.fillWidth: true; title: qsTr("System health")
        description: qsTr("Run Windows' own read-only checks and, separately, its repair tools, and watch their output as it happens.")
    }
    Panel {
        objectName: "healthBlocked"
        visible: page.health.blockedReason !== ""
        Layout.fillWidth: true
        InlineBanner { Layout.fillWidth: true; kind: "warning"; text: page.health.blockedReason }
        AppButton {
            visible: page.health.supported && page.health.available && !page.health.elevated
            objectName: "healthRestartAdmin"
            text: qsTr("Restart as administrator"); iconName: "lock"; variant: "primary"
            onClicked: page.app.scanner.elevation.restartElevated()
        }
    }
    Panel {
        objectName: "healthChecks"
        Layout.fillWidth: true
        UiText { text: qsTr("Read-only checks"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("These checks only read. They do not repair, change or delete anything, and they do not contact Windows Update. Each check uses Windows' tools from the System32 folder and shows the tool's own words. One check runs at a time.")
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        Repeater {
            model: page.health.commands
            Rectangle {
                id: row
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: rowBody.implicitHeight + Theme.spacing24
                radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border
                ColumnLayout {
                    id: rowBody
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing12 }
                    spacing: Theme.spacing8
                    UiText { text: row.modelData.title; font.weight: Theme.semibold; Layout.fillWidth: true }
                    UiText { text: row.modelData.description; color: Theme.textSecondary; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: Theme.spacing12
                        AppComboBox {
                            visible: row.modelData.needsDrive
                            objectName: "healthDrive"
                            label: qsTr("Drive")
                            width: Theme.buttonLg * 3
                            model: page.health.drives.map(d => d + ":")
                            enabled: page.health.drives.length > 0 && !page.health.running
                            onActivated: page.selectedDrive = page.health.drives[currentIndex]
                            Accessible.description: qsTr("Local fixed drive to check")
                        }
                        AppButton {
                            objectName: "runCheck_" + row.modelData.id
                            text: qsTr("Run check"); iconName: "play"; variant: "primary"; size: "sm"
                            enabled: page.health.canRun && (!row.modelData.needsDrive || page.selectedDrive !== "")
                            tip: page.health.canRun ? qsTr("Starts this read-only check") : (page.health.blockedReason || qsTr("Another check is running"))
                            onClicked: page.run(row.modelData.id, row.modelData.needsDrive)
                        }
                    }
                }
            }
        }
        UiText { visible: page.health.drives.length === 0 && page.health.supported; text: qsTr("No local fixed drives were found, so the disk check is unavailable."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    Panel {
        objectName: "healthRun"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: page.health.running ? page.health.currentTitle : qsTr("Latest run"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            AppButton {
                objectName: "cancelCheck"
                visible: page.health.running && page.health.canStop
                text: qsTr("Stop"); iconName: "x"; size: "sm"
                tip: page.health.stopNote
                onClicked: page.health.cancel()
            }
        }
        InlineBanner {
            objectName: "healthNoStop"
            visible: page.health.running && !page.health.canStop
            Layout.fillWidth: true; kind: "warning"
            text: page.health.stopNote
        }
        UiText { visible: page.health.running; text: page.health.currentCommand; mono: true; font.pixelSize: Theme.caption; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        ProgressBar {
            visible: page.health.running || page.health.progress >= 0
            Layout.fillWidth: true; implicitHeight: Theme.progressHeight
            indeterminate: page.health.running && page.health.progress < 0
            from: 0; to: 100; value: Math.max(0, page.health.progress)
            Accessible.name: qsTr("Check progress")
        }
        UiText { visible: page.health.running && page.health.progress < 0; text: qsTr("This tool has not reported a percentage yet."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        UiText { visible: page.health.running && page.health.progress >= 0; text: qsTr("%1% as reported by the tool").arg(page.health.progress); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        UiText { text: page.health.status; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        ColumnLayout {
            objectName: "healthResult"
            visible: !page.health.running && page.health.lastResult.outcome !== undefined
            Layout.fillWidth: true; spacing: Theme.spacing8
            RowLayout {
                Layout.fillWidth: true; spacing: Theme.spacing8
                Badge { text: page.health.lastResult.outcomeLabel || ""; kind: page.badgeKind(page.health.lastResult.outcome) }
                UiText { text: page.health.lastResult.title || ""; font.weight: Theme.semibold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            }
            UiText { text: page.health.lastResult.text || ""; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            UiText { text: qsTr("This is the tool's result, not a verdict from ZeroDay Scanner. A check that found nothing does not prove Windows is healthy."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        }
        UiText { visible: page.health.currentLogPath !== ""; text: qsTr("Log file"); font.weight: Theme.semibold; Layout.fillWidth: true }
        UiText { visible: page.health.currentLogPath !== ""; text: Format.nativePath(page.health.currentLogPath); mono: true; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            visible: page.health.currentLogPath !== ""
            AppButton { text: qsTr("Show log file"); iconName: "folder"; size: "sm"; enabled: !page.health.running; onClicked: page.health.revealLog(page.health.currentLogPath) }
        }
        UiText { text: qsTr("Windows keeps its own detailed logs: DISM writes to %1 and system file repairs and violations go to %2.").arg(Format.nativePath(page.health.dismLogPath)).arg(Format.nativePath(page.health.componentLogPath)); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    }
    Panel {
        objectName: "healthLogPanel"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: qsTr("Live output"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            AppButton { objectName: "copyHealthLog"; text: qsTr("Copy log"); iconName: "copy"; size: "sm"; enabled: logView.count > 0; tip: qsTr("Copies the lines shown here. The log file has everything."); onClicked: { page.health.copyLog(); page.app.notify(qsTr("Log copied")) } }
        }
        UiText { visible: page.health.droppedLines > 0; text: qsTr("The first %1 lines are only in the log file.").arg(page.health.droppedLines); color: Theme.warning; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        Rectangle {
            Layout.fillWidth: true; implicitHeight: Theme.popupHeight
            radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border; clip: true
            ListView {
                id: logView
                objectName: "healthLog"
                anchors { fill: parent; margins: Theme.spacing8 }
                clip: true
                model: page.health.logLines
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: AppScrollBar {}
                delegate: UiText {
                    required property string modelData
                    width: logView.width - Theme.spacing16
                    text: modelData; mono: true; font.pixelSize: Theme.caption; wrapMode: Text.WrapAnywhere
                }
                onCountChanged: if (page.followLog) Qt.callLater(positionViewAtEnd)
                onMovementEnded: page.followLog = atYEnd
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Live output of the check")
            }
            UiText {
                visible: logView.count === 0
                anchors.centerIn: parent; width: parent.width - Theme.spacing32
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("No output yet. Output appears here line by line while a check runs.")
                color: Theme.textMuted
            }
        }
    }
    Panel {
        objectName: "healthRepairs"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText { text: qsTr("Repairs"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            Badge { text: qsTr("Changes Windows"); kind: "warning" }
        }
        UiText {
            text: qsTr("These tools change Windows, so they are kept apart from the read-only checks above. Run a check first. Each repair starts only after a confirmation that shows the exact command, what it changes, how long it takes, whether it contacts Windows Update and what happens at restart. Repairs never run from schedules, the tray or watched folders, and ZeroDay Scanner never restarts the PC.")
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        Repeater {
            objectName: "healthRepairList"
            model: page.health.repairs
            Rectangle {
                id: repairRow
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: repairBody.implicitHeight + Theme.spacing24
                radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.warning
                ColumnLayout {
                    id: repairBody
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing12 }
                    spacing: Theme.spacing8
                    UiText { text: repairRow.modelData.title; font.weight: Theme.semibold; Layout.fillWidth: true }
                    UiText { text: repairRow.modelData.description; color: Theme.textSecondary; Layout.fillWidth: true }
                    UiText { text: repairRow.modelData.stopNote; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: Theme.spacing12
                        AppComboBox {
                            visible: repairRow.modelData.needsDrive
                            objectName: "repairDrive"
                            label: qsTr("Drive")
                            width: Theme.buttonLg * 3
                            model: page.health.drives.map(d => d + ":")
                            enabled: page.health.drives.length > 0 && !page.health.running
                            onActivated: page.repairDrive = page.health.drives[currentIndex]
                            Accessible.description: qsTr("Local fixed drive to repair")
                        }
                        AppButton {
                            objectName: "runRepair_" + repairRow.modelData.id
                            text: qsTr("Repair…"); iconName: "shield-check"; size: "sm"
                            enabled: page.health.canRun && (!repairRow.modelData.needsDrive || page.repairDrive !== "")
                            tip: page.health.canRun ? qsTr("Shows what this repair does and asks you to confirm") : (page.health.blockedReason || qsTr("Another tool is running"))
                            onClicked: repairDialog.openFor(repairRow.modelData.id, repairRow.modelData.needsDrive ? page.repairDrive : "", false)
                        }
                    }
                }
            }
        }
        UiText {
            text: qsTr("A disk repair scheduled for the next restart can be cancelled before restarting with chkntfs /x followed by the drive letter, in an administrator command prompt.")
            color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    Panel {
        objectName: "healthWizard"
        Layout.fillWidth: true
        UiText { text: qsTr("Guided repair"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("Walks through the usual order: component store quick check, full scan, component store repair only if DISM reported a problem, system file repair, then a read-only re-check and a summary. Nothing runs on its own: you click Run for every step, and each repair asks for confirmation first.")
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        AppButton {
            visible: !page.wizard.active
            objectName: "wizardStart"
            text: qsTr("Start guided repair"); iconName: "play"; variant: "primary"
            enabled: page.health.blockedReason === ""
            onClicked: page.health.wizardStart()
        }
        Repeater {
            objectName: "wizardSteps"
            model: page.wizard.active ? page.wizard.steps : []
            Rectangle {
                id: stepRow
                required property var modelData
                required property int index
                readonly property bool current: page.wizard.current === modelData.id
                visible: modelData.id !== "summary"
                Layout.fillWidth: true
                implicitHeight: visible ? stepBody.implicitHeight + Theme.spacing24 : 0
                radius: Theme.radiusSm; color: Theme.surfaceRaised
                border.color: current ? Theme.accent : Theme.border; border.width: current ? Theme.focusWidth : Theme.hairline
                ColumnLayout {
                    id: stepBody
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing12 }
                    spacing: Theme.spacing8
                    RowLayout {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        UiText { text: qsTr("%1. %2").arg(stepRow.index + 1).arg(stepRow.modelData.title); font.weight: Theme.semibold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        Badge { visible: stepRow.modelData.repair; text: qsTr("Repair"); kind: "warning" }
                        Badge { text: stepRow.modelData.outcomeLabel !== "" && stepRow.modelData.state === "done" ? stepRow.modelData.outcomeLabel : page.stepLabel(stepRow.modelData.state)
                                kind: stepRow.modelData.state === "done" ? page.badgeKind(stepRow.modelData.outcome) : page.stepBadge(stepRow.modelData.state) }
                    }
                    UiText { text: stepRow.modelData.commandText; mono: true; font.pixelSize: Theme.caption; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText { visible: stepRow.modelData.note !== ""; text: stepRow.modelData.note; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    Flow {
                        visible: stepRow.current && (stepRow.modelData.state === "ready" || stepRow.modelData.state === "needs_attention")
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        AppButton {
                            objectName: stepRow.current ? "wizardRun" : ""
                            text: stepRow.modelData.repair ? qsTr("Repair…") : (stepRow.modelData.state === "needs_attention" ? qsTr("Run again") : qsTr("Run"))
                            iconName: "play"; variant: "primary"; size: "sm"
                            enabled: page.health.canRun
                            tip: page.health.canRun ? (stepRow.modelData.repair ? qsTr("Shows what this repair does and asks you to confirm") : qsTr("Runs this read-only check")) : (page.health.blockedReason || qsTr("Another tool is running"))
                            onClicked: page.runWizardStep()
                        }
                        AppButton {
                            objectName: stepRow.current ? "wizardSkip" : ""
                            text: qsTr("Skip step"); size: "sm"
                            enabled: page.wizard.canSkip && !page.health.running
                            tip: qsTr("A skipped step has no result and is not counted as clean")
                            onClicked: page.health.wizardSkip()
                        }
                    }
                }
            }
        }
        ColumnLayout {
            objectName: "wizardSummary"
            visible: page.wizard.finished === true
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText { text: qsTr("Summary"); font.weight: Theme.semibold; Layout.fillWidth: true }
            Repeater {
                model: page.wizard.finished ? page.wizard.summary : []
                UiText { required property string modelData; text: "• " + modelData; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            }
            UiText { text: qsTr("Each result is what the tool stated, not a verdict from ZeroDay Scanner."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
        AppButton {
            visible: page.wizard.active
            objectName: "wizardClose"
            text: page.wizard.finished ? qsTr("Close guided repair") : qsTr("Leave guided repair"); size: "sm"
            enabled: !(page.health.running && page.wizard.currentState === "running")
            onClicked: page.health.wizardClose()
        }
    }
    Panel {
        objectName: "imageBackupPanel"
        Layout.fillWidth: true
        UiText { text: qsTr("Windows image backup"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            Layout.fillWidth: true; color: Theme.textSecondary
            text: qsTr("Create a one-time VSS copy backup of the volumes Windows marks critical. Choose a different writable drive. Recovery uses Windows Recovery Environment; restore has not been acceptance-tested in this build.")
        }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppComboBox {
                id: backupDrive
                label: qsTr("Backup destination")
                width: Theme.commandWidth
                model: page.backup.targets.map(item => item.drive + " · " + (item.name || qsTr("Drive")) + " · " + Format.bytes(item.free) + qsTr(" free"))
                enabled: !page.backup.running && page.backup.targets.length > 0
                onActivated: page.backupTarget = page.backup.targets[currentIndex].drive
            }
            AppButton { text: qsTr("Refresh drives"); iconName: "refresh-cw"; enabled: !page.backup.running; onClicked: page.backup.refreshTargets() }
            AppButton {
                objectName: "createImageBackup"; text: page.backup.running ? qsTr("Backup running") : qsTr("Review image backup…")
                iconName: "hard-drive"; variant: "primary"
                enabled: page.backupTarget !== "" && !page.backup.running
                onClicked: {
                    page.backupDescription = page.backup.describe(page.backupTarget)
                    if (page.backupDescription.ok) backupConfirm.open(); else page.app.notify(page.backupDescription.message)
                }
            }
        }
        InlineBanner { Layout.fillWidth: true; visible: !page.backup.elevated; kind: "warning"; text: qsTr("Administrator mode is required to create the backup.") }
        InlineBanner { Layout.fillWidth: true; visible: page.backup.targets.length === 0; kind: "warning"; text: qsTr("No separate writable destination drive is available.") }
        UiText { Layout.fillWidth: true; text: page.backup.status; color: Theme.textSecondary }
        ListView {
            visible: page.backup.logLines.length > 0
            Layout.fillWidth: true; Layout.preferredHeight: Theme.shortTableHeight
            model: page.backup.logLines; clip: true
            ScrollBar.vertical: AppScrollBar {}
            delegate: UiText { required property string modelData; width: ListView.view.width; text: modelData; mono: true; font.pixelSize: Theme.caption; wrapMode: Text.WrapAnywhere }
        }
    }
    Panel {
        objectName: "healthHistoryPanel"
        Layout.fillWidth: true
        UiText { text: qsTr("History"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        EmptyState {
            visible: page.health.history.length === 0
            Layout.fillWidth: true; iconName: "activity"; title: qsTr("No runs recorded")
            description: page.health.available ? qsTr("Finished checks are listed here with their exit code and result.") : qsTr("Local storage is unavailable, so history is not kept.")
        }
        Repeater {
            objectName: "healthHistory"
            model: page.health.history
            Rectangle {
                id: item
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: itemBody.implicitHeight + Theme.spacing24
                radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border
                ColumnLayout {
                    id: itemBody
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing12 }
                    spacing: Theme.spacing8
                    RowLayout {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        UiText { text: item.modelData.title; font.weight: Theme.semibold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        Badge { text: item.modelData.outcomeLabel; kind: page.badgeKind(item.modelData.outcome) }
                    }
                    UiText { text: qsTr("Started %1").arg(item.modelData.started) + (item.modelData.exitCode !== undefined && item.modelData.exitCode !== null && item.modelData.exitCode !== "" ? qsTr(" - exit code %1").arg(item.modelData.exitCode) : ""); color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    UiText { visible: item.modelData.text !== ""; text: item.modelData.text; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    AppButton { visible: item.modelData.logPath !== ""; text: qsTr("Show log file"); iconName: "folder"; size: "sm"; onClicked: page.health.revealLog(item.modelData.logPath) }
                }
            }
        }
    }
    UiText { text: qsTr("Requires administrator mode. Run checks and repairs with the computer on AC power. Notifications show the result only, never paths."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24; wrapMode: Text.WordWrap }
    RepairConfirmDialog {
        id: repairDialog
        health: page.health
        onStarted: message => page.app.notify(message)
    }
    ConfirmDialog {
        id: backupConfirm
        title: qsTr("Create a Windows image backup?")
        message: page.backupDescription.message || ""
        confirmText: qsTr("Start image backup")
        variant: "primary"
        canConfirm: backupAck.checked
        UiText { text: page.backupDescription.command || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        AppCheckBox {
            id: backupAck
            text: qsTr("I selected the destination and understand recovery has not been tested in this build.")
            Layout.fillWidth: true
        }
        onOpened: backupAck.checked = false
        onConfirmed: {
            const result = page.backup.start(page.backupTarget, page.backupDescription.command)
            page.app.notify(result.message)
        }
    }
}
