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
    anchors.centerIn: Overlay.overlay
    width: Math.min(Theme.dialogWidth, parent ? parent.width - Theme.spacing48 : Theme.dialogWidth)
    padding: Theme.spacing24
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    header: UiText { text: control.title; font.pixelSize: Theme.subtitle; font.weight: Theme.semibold; padding: Theme.spacing24; bottomPadding: Theme.spacing8 }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    contentItem: ColumnLayout {
        id: body; spacing: Theme.spacing16
        UiText { text: control.message; Layout.fillWidth: true; color: Theme.textSecondary; visible: text !== "" }
    }
    footer: DialogButtonBox {
        padding: Theme.spacing24; spacing: Theme.spacing8
        background: Item {}
        AppButton { text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole; onClicked: control.close() }
        AppButton { objectName: "confirmAction"; text: control.confirmText; variant: control.variant; enabled: control.canConfirm; DialogButtonBox.buttonRole: DialogButtonBox.ActionRole; onClicked: { control.confirmed(); control.close() } }
    }
    onOpened: forceActiveFocus()
}
