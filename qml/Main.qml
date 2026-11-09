import QtQuick

import QtQuick.Controls

import QtQuick.Layouts

import "components"



ApplicationWindow {

    id: root

    required property var scanner

    required property bool storageReady

    required property string storageMessage

    required property string storagePath

    readonly property var investigation: scanner.investigation

    readonly property var response: scanner.response

    readonly property bool busy: scanner.running || investigation.busy || response.busy

    readonly property bool canCollect: storageReady && !busy

    property int currentPage: 0

    property bool darkMode: scanner.darkTheme

    readonly property var pages: [

        {title: qsTr("Overview"), icon: "layout-dashboard", file: "OverviewPage"},

        {title: qsTr("Files"), icon: "files", file: "FilesPage"},

        {title: qsTr("Findings"), icon: "shield", file: "FindingsPage"},

        {title: qsTr("Network"), icon: "globe", file: "NetworkPage"},

        {title: qsTr("Quarantine"), icon: "archive", file: "QuarantinePage"},

        {title: qsTr("History"), icon: "clock", file: "HistoryPage"},

        {title: qsTr("Settings"), icon: "settings", file: "SettingsPage"}

    ]

    title: qsTr("ZeroDay Scanner")

    width: Theme.initialWidth; height: Theme.initialHeight

    minimumWidth: Theme.minWidth; minimumHeight: Theme.minHeight

    visible: true

    color: Theme.background

    font.family: Theme.sans

    font.pixelSize: Theme.body

    Binding { target: Theme; property: "dark"; value: root.darkMode }

    Binding { target: Theme; property: "reducedMotion"; value: root.scanner.ui.reducedMotion }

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

    function revokeTrust(sha256) {

        if (investigation.revokeTrust(sha256)) notify(qsTr("Trust removed; matching findings return to review"))

        else notify(investigation.status)

    }

    function lookupVirusTotal(sha256) { dialogs.virusTotal(sha256) }

    function exportTrust() { dialogs.exportTrust() }

    function importTrust() { dialogs.importTrust() }

    function runCheck(module) {

        if (!canCollect) return

        if (module === "registry") investigation.scanRegistry()

        else if (module === "browser") investigation.scanBrowsers()

        else if (module === "host") investigation.scanHost()

        else if (module === "patterns") investigation.scanPatterns(scanner.selectedRoot)

        else if (module === "network") investigation.scanNetwork()

        if (module !== "network") currentPage = 2

    }

    Shortcut { sequence: "Ctrl+K"; onActivated: root.openCommands() }

    Connections { target: root.scanner.ui; function onCopied() { root.notify(qsTr("Copied to clipboard")) } }

    Connections {

        target: root.response

        function onOperationFinished(ok, message) {

            const selected = root.response.selection

            if (ok && selected.action === "quarantine") root.notify(message, qsTr("Restore…"), () => root.respond(selected.id, "restore"))

            else root.notify(message)

        }

    }

    RowLayout {

        anchors.fill: parent; spacing: 0

        AppSidebar { id: sidebar; objectName: "sidebar"; app: root; collapsed: root.width < Theme.sidebarCollapse; Layout.fillHeight: true }

        ColumnLayout {

            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0

            AppHeader { app: root; Layout.fillWidth: true }

            InlineBanner { visible: !root.storageReady; text: root.storageMessage; kind: "danger"; Layout.fillWidth: true; Layout.leftMargin: Theme.spacing24; Layout.rightMargin: Theme.spacing24 }

            Loader {

                id: pageLoader; objectName: "pageLoader"

                Layout.fillWidth: true; Layout.fillHeight: true

                Layout.margins: Theme.spacing24

                Layout.topMargin: Theme.spacing16

                function loadPage() { setSource("pages/" + root.pages[root.currentPage].file + ".qml", {app: root}) }

                Component.onCompleted: loadPage()

                Connections { target: root; function onCurrentPageChanged() { pageLoader.loadPage() } }

                onLoaded: pageFade.restart()

                NumberAnimation { id: pageFade; target: pageLoader; property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base; easing.type: Theme.ease }

            }

        }

    }

    WorkspaceDialogs { id: dialogs; app: root }

    CommandPalette { id: commands; app: root; parent: Overlay.overlay }

    Toast { id: toast; parent: Overlay.overlay }

}

