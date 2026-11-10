import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    readonly property var watch: app.scanner.watch
    property string formMessage: ""

    function addChosen(url) {
        const result = watch.addFolder(watch.pathFromUrl(url))
        formMessage = result.ok ? "" : result.message
        if (result.ok) app.notify(result.message)
    }
    function badgeKind(state) { return state === "watching" ? "success" : state === "error" ? "danger" : state === "paused" ? "warning" : "info" }

    PageHeader {
        Layout.fillWidth: true; title: qsTr("Watched folders")
        description: qsTr("Optionally check new and changed files in folders you choose, such as Downloads, while ZeroDay Scanner is open.")
    }
    Panel {
        objectName: "watchRules"
        Layout.fillWidth: true
        UiText { text: qsTr("Watched folders are not real-time protection"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("A file is checked a few seconds after it stops changing, with the same read-only checks as the Scan center: its SHA-256, the rules, and published indicators. Nothing is blocked before it runs, and nothing is quarantined, deleted, moved or changed."); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: qsTr("Changes can be missed: while the app is closed, while watching is paused, or if the system drops notifications when too many files change at once. Missed changes are shown as a coverage gap, with a button to check the whole folder. Partial downloads and temporary files are skipped until they get their final name. Notifications show counts, never file paths."); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: qsTr("Everything is off until you add a folder and switch it on. Pausing lasts until you resume or restart the app."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    InlineBanner {
        visible: !page.watch.supported
        Layout.fillWidth: true; kind: "warning"
        text: qsTr("Watching folders is only available on Windows for now.")
    }
    Panel {
        objectName: "watchList"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: qsTr("Your folders"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            AppButton { objectName: "pauseWatching"; text: page.watch.paused ? qsTr("Resume all") : qsTr("Pause all"); iconName: page.watch.paused ? "play" : "clock"; size: "sm"; visible: page.watch.folders.length > 0; onClicked: page.watch.setPaused(!page.watch.paused) }
            AppButton { objectName: "addWatchedFolder"; text: qsTr("Add folder"); iconName: "folder"; variant: "primary"; size: "sm"; enabled: page.watch.available; onClicked: folderDialog.open() }
        }
        UiText { objectName: "watchSummary"; text: page.watch.summary; color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { visible: page.formMessage !== ""; text: page.formMessage; color: Theme.danger; Layout.fillWidth: true }
        EmptyState {
            visible: page.watch.folders.length === 0
            Layout.fillWidth: true; iconName: "folder"; title: qsTr("No watched folders")
            description: page.watch.available ? qsTr("Nothing is watched. Add a folder, then switch it on.") : qsTr("Local storage is unavailable, so watched folders are disabled.")
        }
        Repeater {
            objectName: "watchedFolderRows"
            model: page.watch.folders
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
                    RowLayout {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        UiText { text: qsTr("Folder"); font.weight: Theme.semibold; Layout.fillWidth: true }
                        Badge { text: row.modelData.scanning ? qsTr("Checking") : row.modelData.stateText; kind: row.modelData.scanning ? "info" : page.badgeKind(row.modelData.state) }
                    }
                    UiText { text: Format.nativePath(row.modelData.path); mono: true; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText { visible: row.modelData.message !== ""; text: row.modelData.message; color: Theme.danger; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: Theme.spacing16
                        UiText { text: qsTr("Files checked (this session): %1").arg(row.modelData.checked); color: Theme.textSecondary }
                        UiText { text: qsTr("Waiting: %1").arg(row.modelData.queued); color: Theme.textSecondary }
                        UiText { text: qsTr("Need review: %1").arg(row.modelData.review); color: Theme.textSecondary }
                        UiText { text: qsTr("Could not be read: %1").arg(row.modelData.unreadable); color: row.modelData.unreadable > 0 ? Theme.warning : Theme.textSecondary }
                    }
                    UiText { text: row.modelData.lastEvent !== "" ? qsTr("Last activity: %1").arg(row.modelData.lastEvent) : qsTr("No activity yet."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                    UiText { visible: row.modelData.lastResult !== ""; text: row.modelData.lastResult; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.Wrap }
                    UiText { visible: row.modelData.gap !== ""; objectName: "watchGap"; text: qsTr("Coverage gap: %1").arg(row.modelData.gap); color: Theme.warning; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        ToggleSwitch { text: qsTr("Watch this folder"); checked: row.modelData.enabled; onToggled: page.watch.setEnabled(row.modelData.id, checked) }
                        AppButton { objectName: "rescanFolder"; text: row.modelData.rescanOffered ? qsTr("Check folder now (gap)") : qsTr("Check folder now"); iconName: "search"; size: "sm"; variant: row.modelData.rescanOffered ? "primary" : "secondary"; enabled: !row.modelData.scanning; tip: qsTr("Reads every file in this folder with the same read-only checks"); onClicked: { const r = page.watch.rescan(row.modelData.id); app.notify(r.message) } }
                        AppButton { text: qsTr("Remove"); iconName: "trash-2"; size: "sm"; variant: "danger"; onClicked: removeConfirm.ask(row.modelData) }
                    }
                }
            }
        }
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Choose a folder to watch")
        onAccepted: page.addChosen(selectedFolder)
    }
    ConfirmDialog {
        id: removeConfirm
        objectName: "removeWatchedDialog"
        property var entry: ({})
        function ask(row) { entry = row; open() }
        title: qsTr("Stop watching this folder?")
        message: qsTr("The folder is removed from this list. Files in it, and findings already saved, are not touched.")
        confirmText: qsTr("Remove from list")
        UiText { text: Format.nativePath(removeConfirm.entry.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        onConfirmed: page.watch.removeFolder(entry.id)
    }
    UiText { text: qsTr("Watched-folder checks wait while a scan from the Scan center is running."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
