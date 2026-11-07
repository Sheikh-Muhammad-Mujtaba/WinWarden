import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Dialog {
    id: control
    property string message: ""
    property string confirmText: qsTr("Confirm")
    property string variant: "danger"
    property bool canConfirm: true
    signal confirmed()
    default property alias fields: body.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Theme.dialogWidth, parent ? parent.width - Theme.spacing48 : Theme.dialogWidth)
    padding: Theme.spacing24
    Overlay.modal: Rectangle { color: Theme.overlay }
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    header: UiText { text: control.title; font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; padding: Theme.spacing24; bottomPadding: Theme.spacing8 }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    contentItem: ColumnLayout {
        id: body; spacing: Theme.spacing16
        UiText { text: control.message; Layout.fillWidth: true; color: Theme.textSecondary; visible: text !== "" }
    }
    footer: Pane {
        padding: Theme.spacing24
        background: Item {}
        contentItem: RowLayout {
            spacing: Theme.spacing8
            Item { Layout.fillWidth: true }
            AppButton { text: qsTr("Cancel"); onClicked: control.close() }
            AppButton { objectName: "confirmAction"; text: control.confirmText; variant: control.variant; enabled: control.canConfirm; onClicked: { control.confirmed(); control.close() } }
        }
    }
    onOpened: forceActiveFocus()
}
