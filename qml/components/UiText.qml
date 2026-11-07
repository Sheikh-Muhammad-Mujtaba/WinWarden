import QtQuick
import QtQuick.Controls
import ".."
Label {
    property bool plainDataLabel: true
    property bool mono: false
    textFormat: Text.PlainText
    font.family: mono ? Theme.monoFamily : Theme.sans
    font.pixelSize: mono ? Theme.mono : Theme.body
    color: Theme.textPrimary
    lineHeight: Theme.lineHeight
    wrapMode: Text.Wrap
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
