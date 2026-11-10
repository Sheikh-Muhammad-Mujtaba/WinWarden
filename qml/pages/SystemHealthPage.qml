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
    property string selectedDrive: health.drives.length > 0 ? health.drives[0] : ""
    property bool followLog: true
    function badgeKind(outcome) {
        return outcome === "no_problems_reported" ? "success" : outcome === "problems_reported" ? "warning"
             : outcome === "failed" || outcome === "not_started" ? "danger" : "info"
    }
    function run(id, needsDrive) {
        const result = health.run(id, needsDrive ? selectedDrive : "")
        if (!result.ok) app.notify(result.message)
    }

    PageHeader {
        Layout.fillWidth: true; title: qsTr("System health")
        description: qsTr("Run Windows' own read-only health checks and watch their output as it happens.")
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
            text: qsTr("These checks only read. They do not repair, change or delete anything, and they do not contact Windows Update. Each one starts only when you press Run, uses Windows' tools from the System32 folder, and shows the tool's own words. One check runs at a time.")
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
                            text: qsTr("Run"); iconName: "play"; variant: "primary"; size: "sm"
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
                visible: page.health.running
                text: qsTr("Stop check"); iconName: "x"; size: "sm"
                tip: qsTr("Safe: these checks are read-only, so stopping one does not change Windows. You can run it again.")
                onClicked: page.health.cancel()
            }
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
        objectName: "healthRepairsNote"
        Layout.fillWidth: true
        UiText { text: qsTr("Repairs"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        Badge { text: qsTr("Coming next"); kind: "info" }
        UiText {
            text: qsTr("Repair tools are not part of this version. They will be added later as a separate section, each with its own confirmation. Nothing on this page repairs or changes Windows.")
            color: Theme.textSecondary; Layout.fillWidth: true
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
    UiText { text: qsTr("Requires administrator mode. Run checks with the computer on AC power. Notifications show the result only, never paths."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24; wrapMode: Text.WordWrap }
}
