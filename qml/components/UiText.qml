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
    // Extra line spacing only between wrapped lines; a single-line label keeps its natural
    // height so it centres on the icons and controls beside it.
    lineHeight: wrapMode === Text.NoWrap ? 1 : Theme.lineHeight
    verticalAlignment: Text.AlignVCenter
    wrapMode: Text.Wrap
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
