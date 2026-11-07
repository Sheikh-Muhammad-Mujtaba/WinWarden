import QtQuick
import QtQuick.Controls
import ".."
ComboBox {
    id: control
    property string label: qsTr("Choose an option")
    implicitHeight: Theme.buttonMd
    leftPadding: Theme.spacing12; rightPadding: Theme.spacing32
    font.family: Theme.sans; font.pixelSize: Theme.body
    Accessible.name: label
    hoverEnabled: true
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    contentItem: UiText { text: control.displayText || control.label; elide: Text.ElideRight; wrapMode: Text.NoWrap; verticalAlignment: Text.AlignVCenter }
    indicator: AppIcon { x: control.width - width - Theme.spacing8; y: (control.height-height)/2; name: "chevron-down"; color: control.enabled ? Theme.textSecondary : Theme.textMuted }
    background: Rectangle { color: control.down ? Theme.surfaceHover : control.hovered ? Theme.surfaceRaised : Theme.surface; radius: Theme.radiusSm; border.width: control.activeFocus ? Theme.focusWidth : Theme.hairline; border.color: control.activeFocus ? Theme.accent : Theme.borderStrong }
    delegate: ItemDelegate {
        required property int index
        required property var model
        width: control.width; height: Theme.buttonLg
        highlighted: control.highlightedIndex === index
        contentItem: UiText { text: control.textRole ? model[control.textRole] : model.modelData; elide: Text.ElideRight; wrapMode: Text.NoWrap; verticalAlignment: Text.AlignVCenter }
        background: Rectangle { color: parent.highlighted || parent.hovered ? Theme.surfaceHover : Theme.surfaceRaised }
        Accessible.name: contentItem.text
    }
    popup: Popup {
        y: control.height + Theme.spacing4; width: control.width; padding: Theme.spacing4
        implicitHeight: Math.min(contentItem.implicitHeight + Theme.spacing8, Theme.popupHeight)
        contentItem: ListView { clip: true; implicitHeight: contentHeight; model: control.popup.visible ? control.delegateModel : null; currentIndex: control.highlightedIndex; ScrollIndicator.vertical: ScrollIndicator {} }
        background: Rectangle { color: Theme.surfaceRaised; radius: Theme.radiusSm; border.color: Theme.borderStrong }
    }
}
