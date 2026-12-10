import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "components"
ApplicationWindow {
    id: root
    required property var scanner
    required property bool storageReady
    required property string storageMessage
    required property string storagePath
    property bool startMinimized: false
    // Windows: the title bar is drawn here and src/app/window_chrome.cpp supplies the native
    // caption behaviour (drag, snap, resize edges). Otherwise the normal system frame is used.
    property bool customChrome: false
    property bool waitForChrome: false
    property bool chromeMaxHover: false
    property bool chromeMaxPressed: false
    readonly property bool maximized: visibility === Window.Maximized
    readonly property var investigation: scanner.investigation
    readonly property var response: scanner.response
    readonly property bool busy: scanner.running || investigation.busy || response.busy || scanner.backup.running
    readonly property bool canCollect: storageReady && !busy
    property int currentPage: 0
    property bool darkMode: scanner.darkTheme
    property bool quitConfirmed: false
    // Grouped navigation; open pages by file name with openPage(), never by index.
    readonly property var pages: [
        {title: qsTr("Dashboard"), icon: "layout-dashboard", file: "OverviewPage", group: ""},
        {title: qsTr("Scan center"), icon: "play", file: "ScanCenterPage", group: qsTr("Scan")},
        {title: qsTr("Packages"), icon: "shield-check", file: "PackagesPage", group: qsTr("Scan")},
        {title: qsTr("Schedules"), icon: "clock", file: "SchedulesPage", group: qsTr("Scan")},
        {title: qsTr("Watched folders"), icon: "folder", file: "WatchedFoldersPage", group: qsTr("Scan")},
        {title: qsTr("Findings"), icon: "shield", file: "FindingsPage", group: qsTr("Results")},
        {title: qsTr("Files"), icon: "files", file: "FilesPage", group: qsTr("Results")},
        {title: qsTr("Network"), icon: "globe", file: "NetworkPage", group: qsTr("Results")},
        {title: qsTr("Storage usage"), icon: "hard-drive", file: "StoragePage", group: qsTr("Clean up")},
        {title: qsTr("Duplicates"), icon: "copy", file: "DuplicatesPage", group: qsTr("Clean up")},
        {title: qsTr("Storage & caches"), icon: "trash-2", file: "CleanupPage", group: qsTr("Clean up")},
        {title: qsTr("node_modules"), icon: "folder", file: "DependenciesPage", group: qsTr("Clean up")},
        {title: qsTr("Leftovers"), icon: "trash-2", file: "LeftoversPage", group: qsTr("Clean up")},
        {title: qsTr("System health"), icon: "activity", file: "SystemHealthPage", group: qsTr("System")},
        {title: qsTr("Quarantine"), icon: "archive", file: "QuarantinePage", group: qsTr("Records")},
        {title: qsTr("History"), icon: "clock", file: "HistoryPage", group: qsTr("Records")},
        {title: qsTr("Settings"), icon: "settings", file: "SettingsPage", group: qsTr("Settings")}
    ]
    function toggleMaximized() { if (maximized) showNormal(); else showMaximized() }
    function openPage(file) {
        const index = pages.findIndex(page => page.file === file)
        if (index >= 0) currentPage = index
    }
    title: qsTr("ZeroDay Scanner")
    width: Theme.initialWidth; height: Theme.initialHeight
    minimumWidth: Theme.minWidth; minimumHeight: Theme.minHeight
    visible: !startMinimized && !waitForChrome
    color: Theme.background
    font.family: Theme.sans
    font.pixelSize: Theme.body
    Binding { target: Theme; property: "dark"; value: root.darkMode }
    Binding { target: Theme; property: "reducedMotion"; value: root.scanner.ui.reducedMotion }
    Binding { target: Theme; property: "compactDensity"; value: root.scanner.ui.compactDensity }
    function notify(message, label, action) { toast.show(message, label, action) }
    function chooseFolder() { dialogs.chooseFolder() }
    function exportReport() { dialogs.exportReport() }
    function importGeo() { dialogs.importGeo() }
    function forgetScan(id) { dialogs.forgetScan(id) }
    function resetPreferences() { dialogs.resetPreferences() }
    function openCommands() { commands.open() }
    function respond(id, action) {
        if (response.selectAction(id, action)) dialogs.confirmResponse()
        else notify(response.status)
    }
    function deleteVault(id) {
        if (response.selectVaultDelete(id)) dialogs.confirmResponse()
        else notify(response.status)
    }
    function disposition(id, ignored) {
        if (investigation.setIgnored(id, ignored))
            notify(ignored ? qsTr("Finding ignored; evidence retained") : qsTr("Finding returned to review"), qsTr("Undo"), () => investigation.setIgnored(id, !ignored))
        else notify(investigation.status)
    }
    function markSafe(entries) { dialogs.trustFindings(entries) }
    // Batch removal: the page's marks become a request; the shared popup lists every item.
    function requestRemoval(source) {
        if (scanner.removal.prepare(source)) batchRemoval.open()
        else notify(scanner.removal.status)
    }
    function revokeTrust(sha256) {
        if (investigation.revokeTrust(sha256)) notify(qsTr("Trust removed; matching findings return to review"))
        else notify(investigation.status)
    }
    function lookupVirusTotal(sha256) { dialogs.virusTotal(sha256) }
    function exportTrust() { dialogs.exportTrust() }
    function importTrust() { dialogs.importTrust() }
    // Every check goes through the job runner so it is queued, recorded and cancellable.
    function runCheck(module) {
        if (!storageReady) return
        const result = scanner.jobs.startChecks([module], module === "patterns" ? scanner.selectedRoot : "", "")
        notify(result.message)
        if (result.ok && module !== "network") openPage("FindingsPage")
    }
    Shortcut { sequence: "Ctrl+K"; onActivated: root.openCommands() }
    // Closing is always an explicit choice. Background mode is offered only when the
    // Windows notification area is available; a repair still cannot be interrupted.
    onClosing: close => {
        if (root.quitConfirmed) return
        // A running Windows repair cannot be safely stopped, so the window does not close under it.
        if (root.scanner.maintenance.repairRunning) {
            close.accepted = false
            root.notify(qsTr("A Windows repair is running and cannot be safely stopped. The app closes after it finishes."))
            return
        }
        if (root.scanner.backup.running) {
            close.accepted = false
            root.notify(qsTr("A Windows image backup is running. Keep the app open until Windows reports that it finished."))
            return
        }
        close.accepted = false
        closeChoice.open()
    }
    Connections { target: root.scanner.ui; function onCopied() { root.notify(qsTr("Copied to clipboard")) } }
    Connections { target: root.scanner.jobs; function onBatchFinished(label, summary) { root.notify(summary) } }
    Connections { target: root.scanner.removal; function onRestoreFinished(ok, message) { root.notify(message) } }
    Connections {
        target: root.response
        function onOperationFinished(ok, message) {
            const selected = root.response.selection
            if (ok && selected.action === "quarantine") root.notify(message, qsTr("Restore…"), () => root.respond(selected.id, "restore"))
            else root.notify(message)
        }
    }
    ColumnLayout {
        anchors.fill: parent; spacing: 0
        AppHeader { app: root; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
            AppSidebar { id: sidebar; objectName: "sidebar"; app: root; collapsed: root.width < Theme.sidebarCollapse; Layout.fillHeight: true }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                InlineBanner { visible: !root.storageReady; text: root.storageMessage; kind: "danger"; Layout.fillWidth: true; Layout.margins: Theme.pagePadding; Layout.bottomMargin: 0 }
                Loader {
                    id: pageLoader; objectName: "pageLoader"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Layout.margins: Theme.pagePadding
                    Layout.topMargin: Theme.spacing16
                    function loadPage() { setSource("pages/" + root.pages[root.currentPage].file + ".qml", {app: root}) }
                    Component.onCompleted: loadPage()
                    Connections { target: root; function onCurrentPageChanged() { pageLoader.loadPage() } }
                    onLoaded: pageFade.restart()
                    NumberAnimation { id: pageFade; target: pageLoader; property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base; easing.type: Theme.ease }
                }
            }
        }
    }
    // Thin outline for the frameless window (the system draws none once the caption is gone).
    Rectangle {
        anchors.fill: parent; color: Theme.transparent; border.color: Theme.border; border.width: Theme.hairline
        visible: root.customChrome && !root.maximized; z: 1000
    }
    WorkspaceDialogs { id: dialogs; app: root }
    CloseChoiceDialog {
        id: closeChoice
        backgroundAvailable: root.scanner.notifications.trayAvailable
        onKeepRunning: {
            root.scanner.notifications.closeToTray = true
            root.hide()
        }
        onQuitRequested: {
            root.scanner.notifications.closeToTray = false
            root.quitConfirmed = true
            // End the whole app, not just this window (the tray icon would keep it alive).
            root.hide()
            Qt.quit()
        }
    }
    BatchConfirmDialog { id: batchRemoval; app: root }
    CommandPalette { id: commands; app: root; parent: Overlay.overlay }
    Toast { id: toast; parent: Overlay.overlay }
}
