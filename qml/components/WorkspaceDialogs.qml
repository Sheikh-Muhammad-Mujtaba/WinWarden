import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
Item {
    id: root
    objectName: "workspaceDialogs"
    required property var app
    property url restoreDestination: ""
    property string forgetId: ""
    function chooseFolder() { folder.open() }
    function exportReport() { report.open() }
    function importGeo() { geo.open() }
    function forgetScan(id) { forgetId = id; forget.open() }
    function confirmResponse() { restoreDestination = ""; acknowledge.checked = false; response.open() }
    function resetPreferences() { reset.open() }
    FolderDialog { id: folder; title: qsTr("Choose an inventory folder"); onAccepted: root.app.scanner.setRootFromUrl(selectedFolder) }
    FileDialog { id: report; title: qsTr("Export the loaded report"); fileMode: FileDialog.SaveFile; defaultSuffix: "json"; nameFilters: [qsTr("JSON report (*.json)")]; onAccepted: root.app.investigation.exportReport(selectedFile) }
    FileDialog { id: geo; title: qsTr("Import licensed offline location data"); nameFilters: [qsTr("JSON location data (*.json)")]; onAccepted: root.app.investigation.importGeo(selectedFile) }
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
        UiText { text: response.selection.path || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: response.selection.sha256 || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        AppButton { visible: response.restoring; text: qsTr("Choose destination…"); iconName: "folder"; onClicked: restore.open() }
        UiText { visible: response.restoring; text: root.restoreDestination.toString(); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        ToggleSwitch { id: acknowledge; objectName: "deleteAcknowledgement"; visible: response.deleting; text: qsTr("I understand this cannot be undone"); Layout.fillWidth: true }
        onConfirmed: root.app.response.execute(selection.path, selection.sha256, root.restoreDestination)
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
