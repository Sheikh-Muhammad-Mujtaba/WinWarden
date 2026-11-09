import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Popup {
    id: root
    required property var app
    objectName: "commandPalette"
    anchors.centerIn: Overlay.overlay
    width: Math.min(Theme.commandWidth, parent.width - Theme.spacing48)
    padding: Theme.spacing16; modal: true; focus: true
    Overlay.modal: Rectangle { color: Theme.overlay }
    readonly property var commands: app.pages.map((page,index) => ({text: page.title, icon: page.icon, page: index})).concat([
        {text: qsTr("Choose scan folder"), icon: "folder", action: "folder"},
        {text: qsTr("Toggle appearance"), icon: "sun", action: "theme"}
    ]).concat(app.scanner.jobs.profiles.map(profile => ({text: qsTr("Start %1").arg(profile.name), icon: "play", profile: profile.id})))
    readonly property var matches: commands.filter(c => c.text.toLowerCase().includes(search.text.toLowerCase()))
    function execute(index) {
        if (index < 0 || index >= matches.length) return
        const command = matches[index]
        if (command.page !== undefined) app.currentPage = command.page
        else if (command.action === "folder") app.chooseFolder()
        else if (command.action === "theme") app.scanner.darkTheme = !app.scanner.darkTheme
        else if (command.profile !== undefined) app.notify(app.scanner.jobs.startProfile(command.profile, app.scanner.selectedRoot).message)
        close()
    }
    onOpened: { search.clear(); list.currentIndex = 0; search.forceActiveFocus() }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    contentItem: ColumnLayout {
        spacing: Theme.spacing12
        SearchField {
            id: search; objectName: "commandSearch"; Layout.fillWidth: true; label: qsTr("Search pages and commands…")
            onTextChanged: list.currentIndex = 0
            Keys.onDownPressed: list.currentIndex = Math.min(list.currentIndex + 1, list.count - 1)
            Keys.onUpPressed: list.currentIndex = Math.max(list.currentIndex - 1, 0)
            onAccepted: root.execute(list.currentIndex)
        }
        ListView {
            id: list; Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.popupHeight)
            clip: true; model: root.matches; currentIndex: 0
            delegate: SidebarItem {
                required property var modelData
                required property int index
                width: list.width; label: modelData.text; iconName: modelData.icon; selected: list.currentIndex === index
                onClicked: root.execute(index)
            }
        }
        UiText { text: list.count ? qsTr("↑ ↓ to navigate · Enter to open · Esc to close") : qsTr("No matching commands"); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true }
    }
}
