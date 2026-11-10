import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// The one confirmation every Windows repair uses (PLAN.md section 14, AGENTS.md "Windows repair
// tools"): the exact command, what it changes, time, network use, restart implications, whether it
// can be stopped, and the answers the app gives to the tool's questions. Every fact comes from the
// C++ MaintenanceController (describeRepair); this file only presents it and sends back the exact
// command text it showed, which the controller checks again before starting anything.
Dialog {
    id: control
    objectName: "repairConfirm"
    required property var health
    property string command: ""
    property string drive: ""
    property bool wizardStep: false
    property string sourceKind: "none"
    property string sourcePath: ""
    property int sourceIndex: 1
    property var info: ({})
    readonly property bool isRestore: command === "dism_restore_health"
    readonly property bool canConfirm: info.ok === true && (info.message || "") === ""
                                       && (!info.needsUpdateAck || updateAck.checked) && (!info.needsRestartAck || restartAck.checked)
    signal started(string message)
    function refresh() {
        info = health.describeRepair({ command: command, drive: drive, sourceKind: sourceKind, sourcePath: sourcePath, sourceIndex: sourceIndex })
    }
    function openFor(id, letter, fromWizard) {
        command = id
        drive = letter || ""
        wizardStep = fromWizard === true
        sourceKind = "none"; sourcePath = ""; sourceIndex = 1
        updateAck.checked = false
        restartAck.checked = false
        sourceBox.currentIndex = 0
        refresh()
        open()
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Theme.dialogWidth, parent ? parent.width - Theme.spacing48 : Theme.dialogWidth)
    height: Math.min(implicitHeight, parent ? parent.height - Theme.spacing32 : implicitHeight)
    padding: Theme.spacing24
    topPadding: Theme.spacing8
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Theme.overlay }
    title: info.title ? qsTr("Run repair: %1?").arg(info.title) : qsTr("Run repair?")
    header: UiText { text: control.title; font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; padding: Theme.spacing24; bottomPadding: Theme.spacing8; wrapMode: Text.WordWrap }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    contentItem: Flickable {
        id: flick
        clip: true
        implicitHeight: body.implicitHeight
        contentWidth: width
        contentHeight: body.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar {}
        ColumnLayout {
            id: body
            width: flick.width - Theme.spacing16
            spacing: Theme.spacing12
            InlineBanner { visible: control.info.ok !== true; Layout.fillWidth: true; kind: "danger"; text: control.info.message || "" }
            InlineBanner { visible: control.info.ok === true && (control.info.message || "") !== ""; Layout.fillWidth: true; kind: "warning"; text: control.info.message || "" }
            InlineBanner { visible: control.info.ok === true; Layout.fillWidth: true; kind: "warning"; text: qsTr("This changes Windows. It runs only after you confirm, and ZeroDay Scanner never restarts the PC.") }
            UiText { text: qsTr("Command that will run"); font.weight: Theme.semibold; Layout.fillWidth: true }
            UiText { objectName: "repairCommand"; text: control.info.command || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            ColumnLayout {
                visible: control.isRestore
                Layout.fillWidth: true; spacing: Theme.spacing8
                UiText { text: qsTr("Repair source"); font.weight: Theme.semibold; Layout.fillWidth: true }
                AppComboBox {
                    id: sourceBox
                    objectName: "repairSource"
                    label: qsTr("Repair source")
                    Layout.fillWidth: true
                    model: [qsTr("Windows Update (default)"), qsTr("Install image file (.wim)"), qsTr("Install image file (.esd)"), qsTr("Windows folder of a mounted image")]
                    onActivated: {
                        control.sourceKind = ["none", "wim", "esd", "folder"][currentIndex]
                        control.sourcePath = ""
                        control.refresh()
                    }
                }
                Flow {
                    visible: control.sourceKind !== "none"
                    Layout.fillWidth: true; spacing: Theme.spacing8
                    AppButton {
                        text: control.sourceKind === "folder" ? qsTr("Choose folder…") : qsTr("Choose file…"); iconName: "folder"; size: "sm"
                        onClicked: control.sourceKind === "folder" ? folderPicker.open() : filePicker.open()
                    }
                    SpinBox {
                        visible: control.sourceKind === "wim" || control.sourceKind === "esd"
                        objectName: "repairSourceIndex"
                        from: 1; to: 999; value: control.sourceIndex; editable: true
                        Accessible.name: qsTr("Image index")
                        onValueModified: { control.sourceIndex = value; control.refresh() }
                    }
                }
                UiText { visible: control.sourcePath !== ""; text: Format.nativePath(control.sourcePath); mono: true; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                UiText {
                    visible: control.sourceKind !== "none"
                    text: qsTr("Use an image of the same Windows version and edition. The image index picks the edition (DISM /Get-WimInfo lists them). The path must be on a local drive and contain no spaces.")
                    color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
                }
            }
            Repeater {
                model: [
                    { label: qsTr("What it changes"), key: "changes" },
                    { label: qsTr("Time"), key: "duration" },
                    { label: qsTr("Network"), key: "network" },
                    { label: qsTr("Restart"), key: "restart" },
                    { label: qsTr("Stopping"), key: "stopping" },
                    { label: qsTr("Answers to chkdsk's questions"), key: "answers" },
                    { label: qsTr("Power"), key: "power" }
                ]
                ColumnLayout {
                    required property var modelData
                    visible: (control.info[modelData.key] || "") !== ""
                    Layout.fillWidth: true; spacing: Theme.spacing4
                    UiText { text: modelData.label; font.weight: Theme.semibold; Layout.fillWidth: true }
                    UiText { text: control.info[modelData.key] || ""; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                }
            }
            ToggleSwitch {
                id: updateAck; objectName: "repairUpdateAck"
                visible: control.info.needsUpdateAck === true
                Layout.fillWidth: true
                text: qsTr("I understand DISM may contact Windows Update (Microsoft)")
            }
            ToggleSwitch {
                id: restartAck; objectName: "repairRestartAck"
                visible: control.info.needsRestartAck === true
                Layout.fillWidth: true
                text: qsTr("I saved my work, and I understand the check may run at the next restart")
            }
        }
    }
    footer: Pane {
        padding: Theme.spacing24
        background: Item {}
        contentItem: RowLayout {
            spacing: Theme.spacing8
            Item { Layout.fillWidth: true }
            AppButton { text: qsTr("Cancel"); onClicked: control.close() }
            AppButton {
                objectName: "confirmRepair"
                text: qsTr("Run repair"); variant: "danger"; enabled: control.canConfirm
                onClicked: {
                    const result = control.health.runRepair({ command: control.command, drive: control.drive, sourceKind: control.sourceKind,
                                                              sourcePath: control.sourcePath, sourceIndex: control.sourceIndex,
                                                              confirmedCommand: control.info.command, wizard: control.wizardStep,
                                                              windowsUpdateAcknowledged: updateAck.checked, restartAcknowledged: restartAck.checked })
                    control.started(result.message)
                    if (result.ok) control.close()
                    else control.refresh()
                }
            }
        }
    }
    FileDialog {
        id: filePicker
        title: qsTr("Choose a Windows install image")
        nameFilters: control.sourceKind === "esd" ? [qsTr("ESD image (*.esd)")] : [qsTr("WIM image (*.wim)")]
        onAccepted: { control.sourcePath = control.health.pathFromUrl(selectedFile); control.refresh() }
    }
    FolderDialog {
        id: folderPicker
        title: qsTr("Choose the Windows folder of a mounted image")
        onAccepted: { control.sourcePath = control.health.pathFromUrl(selectedFolder); control.refresh() }
    }
    onOpened: forceActiveFocus()
}
