import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Popup {
    id: toast
    property string message: ""
    property string actionText: ""
    property var action: null
    x: (parent.width - width) / 2
    y: parent.height - height - Theme.spacing24
    width: Math.min(Theme.commandWidth, parent.width - Theme.spacing48)
    padding: Theme.spacing16
    closePolicy: Popup.NoAutoClose
    function show(text, label, callback) { message = text; actionText = label || ""; action = callback || null; open(); timer.restart() }
    background: Rectangle { color: Theme.surfaceRaised; border.color: Theme.borderStrong; radius: Theme.radiusMd }
    contentItem: RowLayout {
        spacing: Theme.spacing12
        AppIcon { name: "info"; color: Theme.accent }
        UiText { text: toast.message; Layout.fillWidth: true; Accessible.role: Accessible.AlertMessage }
        AppButton { text: toast.actionText; visible: text !== ""; size: "sm"; onClicked: { if (toast.action) toast.action(); toast.close() } }
        IconButton { iconName: "x"; label: qsTr("Dismiss notification"); size: "sm"; onClicked: toast.close() }
    }
    Timer { id: timer; interval: Theme.toastTime; onTriggered: toast.close() }
}
