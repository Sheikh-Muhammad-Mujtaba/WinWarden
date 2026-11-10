import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// The one confirmation every batch removal uses (PLAN.md §8 "Removal action").
// It lists every item with its full path, the count and the total size. Recycle Bin
// is the default; "Delete permanently" needs its own acknowledgement. What may run is
// decided by the C++ RemovalController; this file only presents it.
Dialog {
    id: control
    objectName: "batchConfirm"
    required property var app
    readonly property var removal: app.scanner.removal
    readonly property bool reviewing: removal.phase === "review"
    readonly property bool running: removal.phase === "running"
    readonly property bool done: removal.phase === "done"
    readonly property bool canConfirm: removal.canConfirm
    readonly property var summary: removal.summary
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Theme.dialogWidth, parent ? parent.width - Theme.spacing48 : Theme.dialogWidth)
    height: Math.min(implicitHeight, parent ? parent.height - Theme.spacing32 : implicitHeight)
    padding: Theme.spacing24
    topPadding: Theme.spacing8
    modal: true
    focus: true
    closePolicy: running ? Popup.NoAutoClose : Popup.CloseOnEscape
    Overlay.modal: Rectangle { color: Theme.overlay }
    title: done ? qsTr("Removal results · %1").arg(removal.sourceLabel)
         : running ? qsTr("Removing · %1").arg(removal.sourceLabel)
         : qsTr("Remove %1 items? · %2").arg(Format.count(removal.count)).arg(removal.sourceLabel)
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
            UiText {
                visible: control.reviewing
                Layout.fillWidth: true; font.weight: Theme.medium
                text: qsTr("%1 items · %2 in total").arg(Format.count(control.removal.count)).arg(Format.bytes(control.removal.totalBytes))
            }
            InlineBanner {
                visible: control.reviewing && control.removal.noRecycleBinCount > 0 && !control.removal.permanent
                Layout.fillWidth: true; kind: "warning"
                text: qsTr("%1 items are on a drive without a Recycle Bin. They will be skipped unless you choose permanent delete; nothing falls back to permanent deletion on its own.").arg(Format.count(control.removal.noRecycleBinCount))
            }
            InlineBanner {
                visible: control.reviewing && control.removal.registryCount > 0
                Layout.fillWidth: true; kind: "info"
                text: qsTr("%1 registry keys have no Recycle Bin. Each is exported to a verified backup first and deleted only if the backup matches; you can restore it from the Leftovers page.").arg(Format.count(control.removal.registryCount))
            }
            Repeater {
                model: control.reviewing ? control.removal.notes : []
                UiText { required property string modelData; text: modelData; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
            ListView {
                id: itemList; objectName: "batchItems"
                visible: control.reviewing
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
                clip: true; spacing: Theme.spacing8
                model: control.removal.items
                ScrollBar.vertical: AppScrollBar {}
                delegate: ColumnLayout {
                    required property string path
                    required property string label
                    required property string note
                    required property var bytes
                    required property string plan
                    required property bool recycleBin
                    required property bool registry
                    width: ListView.view.width - Theme.spacing16
                    spacing: Theme.spacing4
                    UiText { text: Format.nativePath(path); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText {
                        Layout.fillWidth: true; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.Wrap
                        text: [label, registry ? "" : Format.bytes(bytes), plan].filter(part => !!part).join(" · ")
                    }
                    UiText { visible: note !== ""; text: note; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.Wrap }
                    Badge { visible: !registry && !recycleBin; text: qsTr("No Recycle Bin on this drive"); kind: "warning" }
                }
            }
            ToggleSwitch {
                id: permanentSwitch; objectName: "batchPermanent"
                visible: control.reviewing
                Layout.fillWidth: true
                text: qsTr("Delete permanently (skip Recycle Bin)")
                checked: control.removal.permanent
                onToggled: { control.removal.permanent = checked; checked = Qt.binding(() => control.removal.permanent) }
            }
            ToggleSwitch {
                id: acknowledge; objectName: "batchAcknowledgement"
                visible: control.reviewing && control.removal.permanent
                Layout.fillWidth: true
                text: qsTr("I understand this cannot be undone")
                checked: control.removal.acknowledged
                onToggled: { control.removal.acknowledged = checked; checked = Qt.binding(() => control.removal.acknowledged) }
            }
            UiText {
                visible: control.reviewing
                Layout.fillWidth: true; color: Theme.textMuted; font.pixelSize: Theme.caption
                text: qsTr("Items are removed one at a time. Each is checked again just before it is touched (same file, size and time, not a link, inside the confirmed folder); anything that changed is skipped and listed. Permanent delete is not secure erasure.")
            }
            UiText {
                visible: control.reviewing && control.removal.gateText !== ""
                Layout.fillWidth: true; color: Theme.warning
                text: control.removal.gateText
            }
            UiText {
                visible: control.running
                Layout.fillWidth: true
                text: qsTr("Item %1 of %2").arg(Format.count(Math.min(control.removal.progressDone + 1, control.removal.count))).arg(Format.count(control.removal.count))
            }
            ProgressBar {
                visible: control.running
                Layout.fillWidth: true
                from: 0; to: Math.max(1, control.removal.count); value: control.removal.progressDone
            }
            UiText { visible: control.running; text: Format.nativePath(control.removal.currentPath); mono: true; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            InlineBanner {
                visible: control.done
                Layout.fillWidth: true
                kind: control.summary.failed > 0 || (control.summary.error || "") !== "" ? "warning" : "success"
                text: control.done ? qsTr("%1 removed, %2 partly removed, %3 skipped, %4 failed. %5 freed (as checked before removal).")
                    .arg(control.summary.removed).arg(control.summary.partial).arg(control.summary.skipped).arg(control.summary.failed)
                    .arg(Format.bytes(control.summary.bytes)) + ((control.summary.error || "") !== "" ? " " + control.summary.error : "") : ""
            }
            UiText {
                visible: control.done
                Layout.fillWidth: true; color: Theme.textMuted; font.pixelSize: Theme.caption
                text: qsTr("Removed items stay listed on the page until you search again. Recycle Bin items can be put back from the Recycle Bin.")
            }
            ListView {
                id: resultList; objectName: "batchResults"
                visible: control.done
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
                clip: true; spacing: Theme.spacing8
                model: control.done ? control.removal.results : []
                ScrollBar.vertical: AppScrollBar {}
                delegate: ColumnLayout {
                    required property var modelData
                    width: ListView.view.width - Theme.spacing16
                    spacing: Theme.spacing4
                    Badge {
                        text: modelData.outcome === "removed" ? qsTr("Removed") : modelData.outcome === "partial" ? qsTr("Partly removed")
                            : modelData.outcome === "skipped" ? qsTr("Skipped") : qsTr("Failed")
                        kind: modelData.outcome === "removed" ? "success" : modelData.outcome === "failed" ? "danger" : "warning"
                    }
                    UiText { text: Format.nativePath(modelData.path); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText { text: modelData.reason; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.Wrap }
                }
            }
        }
    }
    footer: Pane {
        padding: Theme.spacing24
        topPadding: Theme.spacing12
        background: Item {}
        contentItem: RowLayout {
            spacing: Theme.spacing8
            Item { Layout.fillWidth: true }
            AppButton { visible: control.reviewing; text: qsTr("Cancel"); onClicked: control.close() }
            AppButton {
                objectName: "batchConfirmAction"
                visible: control.reviewing
                text: control.removal.permanent ? qsTr("Delete permanently")
                    : control.removal.registryCount === control.removal.count ? qsTr("Back up and remove") : qsTr("Move to Recycle Bin")
                variant: "danger"
                enabled: control.canConfirm
                onClicked: control.removal.confirm()
            }
            AppButton { visible: control.running; text: qsTr("Stop after this item"); onClicked: control.removal.cancel() }
            AppButton { visible: control.done; text: qsTr("Close"); variant: "primary"; onClicked: control.close() }
        }
    }
    onClosed: if (!running) removal.dismiss()
    onOpened: forceActiveFocus()
}
