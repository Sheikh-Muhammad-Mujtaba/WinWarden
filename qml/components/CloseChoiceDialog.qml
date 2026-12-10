import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Dialog {
    id: control
    property bool backgroundAvailable: false
    signal keepRunning()
    signal quitRequested()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Theme.dialogWidth, parent ? parent.width - Theme.spacing48 : Theme.dialogWidth)
    padding: Theme.spacing24
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Close ZeroDay Scanner?")
    Overlay.modal: Rectangle { color: Theme.overlay }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    header: UiText {
        text: control.title
        font.pixelSize: Theme.subtitle
        font.weight: Theme.semibold
        padding: Theme.spacing24
        bottomPadding: Theme.spacing8
    }
    contentItem: ColumnLayout {
        spacing: Theme.spacing12
        UiText {
            Layout.fillWidth: true
            text: control.backgroundAvailable
                ? qsTr("Keep scheduled and running read-only scans available from the Windows notification area, or quit the app completely.")
                : qsTr("The Windows notification area is unavailable, so closing will quit the app.")
            color: Theme.textSecondary
        }
        InlineBanner {
            visible: control.backgroundAvailable
            Layout.fillWidth: true
            text: qsTr("Background mode never starts a scan unless you or one of your schedules requested it.")
        }
    }
    footer: Pane {
        padding: Theme.spacing24
        background: Item {}
        contentItem: Flow {
            spacing: Theme.spacing8
            layoutDirection: Qt.RightToLeft
            AppButton {
                text: qsTr("Quit app")
                variant: "danger"
                onClicked: { control.quitRequested(); control.close() }
            }
            AppButton {
                visible: control.backgroundAvailable
                text: qsTr("Run in background")
                variant: "primary"
                onClicked: { control.keepRunning(); control.close() }
            }
            AppButton { text: qsTr("Cancel"); onClicked: control.close() }
        }
    }
    onOpened: forceActiveFocus()
}
