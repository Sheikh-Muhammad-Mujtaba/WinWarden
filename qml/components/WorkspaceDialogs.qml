import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "Format.js" as Format
Item {
    id: root
    objectName: "workspaceDialogs"
    required property var app
    property url restoreDestination: ""
    property string forgetId: ""
    property var trustEntries: []
    property string virusTotalHash: ""
    function chooseFolder() { folder.open() }
    property url lastHtmlReport: ""
    function exportReport() { reportFormat.currentIndex = 0; redactNames.checked = false; reportOptions.open() }
    function importGeo() { geo.open() }
    function forgetScan(id) { forgetId = id; forget.open() }
    function confirmResponse() { restoreDestination = ""; acknowledge.checked = false; response.open() }
    function resetPreferences() { reset.open() }
    function trustFindings(entries) { trustEntries = entries; trustNote.text = ""; trust.open() }
    function virusTotal(sha256) { virusTotalHash = sha256; lookup.open() }
    function exportTrust() { trustExport.open() }
    function importTrust() { trustImport.open() }
    FolderDialog { id: folder; title: qsTr("Choose an inventory folder"); onAccepted: root.app.scanner.setRootFromUrl(selectedFolder) }
    FileDialog { id: report; title: qsTr("Export the loaded report"); fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: [qsTr("JSON report (*.json)")]; onAccepted: { root.app.investigation.exportReport(selectedFile); root.app.notify(root.app.investigation.status) } }
    FileDialog { id: htmlReport; title: qsTr("Save the HTML report"); fileMode: FileDialog.SaveFile; defaultSuffix: "html"; nameFilters: [qsTr("HTML report (*.html)")]; onAccepted: { root.lastHtmlReport = selectedFile; root.app.investigation.exportHtmlReport(selectedFile, redactNames.checked) } }
    Connections {
        target: root.app.investigation
        function onExportFinished(ok, path) {
            if (ok) root.app.notify(root.app.investigation.status, qsTr("Open"), () => Qt.openUrlExternally(root.lastHtmlReport))
            else root.app.notify(root.app.investigation.status)
        }
    }
    ConfirmDialog {
        id: reportOptions; objectName: "reportOptionsDialog"
        title: qsTr("Save scan report")
        message: qsTr("The report lists complete file paths and details about this computer. It is saved only where you choose and is never uploaded.")
        confirmText: qsTr("Choose where to save…"); variant: "primary"
        canConfirm: !!root.app.investigation.report.id && !root.app.investigation.exporting
        SegmentedControl { id: reportFormat; objectName: "reportFormat"; options: [qsTr("HTML (readable)"), qsTr("JSON (for tools)")] }
        UiText {
            text: reportFormat.currentIndex === 0
                ? qsTr("Opens in any browser and prints cleanly. Contains no scripts, links or online content.")
                : qsTr("Machine-readable copy of the saved scan.")
            color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WordWrap
        }
        ToggleSwitch { id: redactNames; objectName: "redactNames"; visible: reportFormat.currentIndex === 0; text: qsTr("Hide the computer and user names (also inside paths)"); Layout.fillWidth: true }
        onConfirmed: reportFormat.currentIndex === 0 ? htmlReport.open() : report.open()
    }
    FileDialog { id: geo; title: qsTr("Import licensed offline location data"); nameFilters: [qsTr("JSON location data (*.json)")]; onAccepted: root.app.investigation.importGeo(selectedFile) }
    FileDialog { id: trustExport; title: qsTr("Export trusted files list"); fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: [qsTr("Trusted list (*.json)")]; onAccepted: { root.app.investigation.exportTrust(selectedFile); root.app.notify(root.app.investigation.status) } }
    FileDialog { id: trustImport; title: qsTr("Import trusted files list"); nameFilters: [qsTr("Trusted list (*.json)")]; onAccepted: { root.app.investigation.importTrust(selectedFile); root.app.notify(root.app.investigation.status) } }
    FileDialog { id: restore; title: qsTr("Choose a new restore destination"); fileMode: FileDialog.SaveFile; onAccepted: root.restoreDestination = selectedFile }
    ConfirmDialog {
        id: response; objectName: "responseDialog"
        readonly property var selection: root.app.response.selection
        readonly property bool restoring: selection.action === "restore"
        readonly property bool deleting: selection.action === "permanent_delete" || selection.action === "delete_vault"
        title: restoring ? qsTr("Restore verified content") : selection.action === "delete_vault" ? qsTr("Delete encrypted vault copy") : deleting ? qsTr("Permanently delete file") : qsTr("Quarantine file")
        message: restoring ? qsTr("Choose a new destination. Existing files are never overwritten; the encrypted vault copy is retained.")
                : deleting ? qsTr("This deletion cannot be undone. It does not guarantee secure erasure.")
                : qsTr("The file is removed only after its encrypted recovery copy and journal are verified.")
        confirmText: restoring ? qsTr("Restore") : deleting ? qsTr("Delete permanently") : qsTr("Quarantine")
        variant: deleting ? "danger" : "primary"
        canConfirm: !root.app.busy && !!selection.sha256 && (!restoring || root.restoreDestination.toString() !== "") && (!deleting || acknowledge.checked)
        UiText { text: Format.nativePath(response.selection.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: response.selection.sha256 || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        AppButton { visible: response.restoring; text: qsTr("Choose destination…"); iconName: "folder"; onClicked: restore.open() }
        UiText { visible: response.restoring; text: root.restoreDestination.toString(); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        ToggleSwitch { id: acknowledge; objectName: "deleteAcknowledgement"; visible: response.deleting; text: qsTr("I understand this cannot be undone"); Layout.fillWidth: true }
        onConfirmed: root.app.response.execute(selection.path, selection.sha256, root.restoreDestination)
    }
    ConfirmDialog {
        id: trust; objectName: "trustDialog"
        title: root.trustEntries.length === 1 ? qsTr("Mark this file as safe?") : qsTr("Mark %1 files as safe?").arg(root.trustEntries.length)
        message: qsTr("Future scans keep recording these files and the rules that fired, but list them under Trusted by you instead of needing review. Trust covers these exact contents (SHA-256) on any path; if a file changes, it is checked again. A match with a published spyware indicator is always shown for review.")
        confirmText: qsTr("Mark as safe"); variant: "primary"
        canConfirm: !root.app.busy && root.trustEntries.length > 0 && trustNote.text.length <= 500
        ListView {
            objectName: "trustItems"
            Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.tableHeight / 2)
            clip: true; model: root.trustEntries; spacing: Theme.spacing8
            ScrollBar.vertical: AppScrollBar {}
            delegate: ColumnLayout {
                required property var modelData
                width: ListView.view.width; spacing: Theme.spacing4
                UiText { text: Format.nativePath(modelData.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                UiText { text: modelData.sha256 || ""; mono: true; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            }
        }
        AppTextField { id: trustNote; objectName: "trustNote"; label: qsTr("Optional note, e.g. checked on VirusTotal 0/72"); maximumLength: 500; Layout.fillWidth: true }
        onConfirmed: {
            const result = root.app.investigation.trustFindings(root.trustEntries.map(entry => entry.id), trustNote.text)
            root.app.notify(result.message || root.app.investigation.status)
        }
    }
    ConfirmDialog {
        id: lookup; objectName: "virusTotalDialog"
        title: qsTr("Look up this hash on VirusTotal?")
        message: qsTr("This opens virustotal.com in your web browser. Your browser sends the SHA-256 below to VirusTotal; ZeroDay Scanner itself does not contact VirusTotal or upload the file. A clean result there is useful context, not proof that a file is safe.")
        confirmText: qsTr("Open in browser"); variant: "primary"
        canConfirm: /^[a-f0-9]{64}$/.test(root.virusTotalHash)
        UiText { text: root.virusTotalHash; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        onConfirmed: Qt.openUrlExternally("https://www.virustotal.com/gui/file/" + root.virusTotalHash)
    }
    ConfirmDialog {
        id: forget
        title: qsTr("Forget scan metadata?")
        message: qsTr("Remove this scan and its observations from local history. Scanned files are unchanged. Records needed for quarantine recovery are protected.")
        confirmText: qsTr("Forget scan")
        onConfirmed: root.app.investigation.forgetScan(root.forgetId)
    }
    ConfirmDialog {
        id: reset
        title: qsTr("Reset preferences?")
        message: qsTr("Restore dark appearance, standard motion and immediate inventory start. Evidence and history are retained.")
        confirmText: qsTr("Reset preferences"); variant: "primary"
        onConfirmed: { root.app.scanner.darkTheme = true; root.app.scanner.ui.resetPreferences(); root.app.notify(qsTr("Preferences reset")) }
    }
}
