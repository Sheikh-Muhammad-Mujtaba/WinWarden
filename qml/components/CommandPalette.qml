import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Fuzzy.js" as Fuzzy
// Ctrl+K palette: fuzzy search over pages and actions, grouped, fully keyboard driven.
Popup {
    id: root
    required property var app
    objectName: "commandPalette"
    anchors.centerIn: Overlay.overlay
    width: Math.min(Theme.commandWidth, parent.width - Theme.spacing48)
    padding: Theme.spacing16; modal: true; focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Theme.overlay }
    readonly property var groups: [qsTr("Recent"), qsTr("Pages"), qsTr("Actions"), qsTr("Scans"), qsTr("Settings")]
    // Names of the most recently run entries, newest first (kept for this session only).
    property var recent: []
    readonly property var entries: {
        const pageGroup = groups[1], actionGroup = groups[2], scanGroup = groups[3], settingGroup = groups[4]
        const list = app.pages.map((page, index) => ({id: "page:" + page.file, text: page.title, icon: page.icon, group: pageGroup, keywords: page.group, page: index}))
        list.push({id: "action:folder", text: qsTr("Choose scan folder"), icon: "folder", group: actionGroup, keywords: "target drive directory", action: "folder"})
        list.push({id: "action:export", text: qsTr("Export report"), icon: "download", group: actionGroup, keywords: "save html json", action: "export"})
        for (const profile of app.scanner.jobs.profiles)
            list.push({id: "scan:" + profile.id, text: qsTr("Start %1").arg(profile.name), icon: "play", group: scanGroup, keywords: "scan run check", profile: profile.id})
        list.push({id: "setting:theme", text: qsTr("Toggle dark and light appearance"), icon: "sun", group: settingGroup, keywords: "theme dark light mode", action: "theme"})
        list.push({id: "setting:motion", text: qsTr("Toggle reduced motion"), icon: "activity", group: settingGroup, keywords: "animation accessibility", action: "motion"})
        list.push({id: "setting:density", text: qsTr("Toggle compact density"), icon: "menu", group: settingGroup, keywords: "spacing comfortable compact", action: "density"})
        list.push({id: "setting:settings", text: qsTr("Open Settings"), icon: "settings", group: settingGroup, keywords: "preferences options", page: app.pages.findIndex(page => page.file === "SettingsPage")})
        return list
    }
    readonly property var matches: {
        const query = search.text
        const found = Fuzzy.rank(entries, query, groups)
        if (query.trim() !== "") return found
        const latest = recent.map(id => entries.find(entry => entry.id === id)).filter(entry => entry !== undefined)
            .map(entry => Object.assign({}, entry, {group: groups[0]}))
        return latest.concat(found)
    }
    readonly property int resultCount: matches.length
    readonly property string firstResultText: matches.length ? matches[0].text : ""
    function execute(index) {
        if (index < 0 || index >= matches.length) return
        const command = matches[index]
        recent = [command.id].concat(recent.filter(id => id !== command.id)).slice(0, 4)
        if (command.page !== undefined) app.currentPage = command.page
        else if (command.action === "folder") app.chooseFolder()
        else if (command.action === "export") app.exportReport()
        else if (command.action === "theme") app.scanner.darkTheme = !app.scanner.darkTheme
        else if (command.action === "motion") app.scanner.ui.reducedMotion = !app.scanner.ui.reducedMotion
        else if (command.action === "density") app.scanner.ui.compactDensity = !app.scanner.ui.compactDensity
        else if (command.profile !== undefined) app.notify(app.scanner.jobs.startProfile(command.profile, app.scanner.selectedRoot).message)
        close()
    }
    function move(step) {
        if (list.count === 0) return
        list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + step))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }
    onOpened: { search.clear(); list.currentIndex = 0; search.forceActiveFocus() }
    background: Rectangle { color: Theme.surface; border.color: Theme.borderStrong; radius: Theme.radiusLg }
    contentItem: ColumnLayout {
        spacing: Theme.spacing8
        SearchField {
            id: search; objectName: "commandSearch"; Layout.fillWidth: true; label: qsTr("Search pages and commands…")
            onTextChanged: list.currentIndex = 0
            Keys.onDownPressed: root.move(1)
            Keys.onUpPressed: root.move(-1)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_PageDown) { root.move(5); event.accepted = true }
                else if (event.key === Qt.Key_PageUp) { root.move(-5); event.accepted = true }
            }
            onAccepted: root.execute(list.currentIndex)
        }
        ListView {
            id: list; objectName: "commandList"; Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, Theme.popupHeight)
            clip: true; model: root.matches; currentIndex: 0; boundsBehavior: Flickable.StopAtBounds
            Accessible.role: Accessible.List; Accessible.name: qsTr("Commands")
            section.property: "group"; section.criteria: ViewSection.FullString
            section.delegate: UiText {
                required property string section
                width: list.width; text: section.toUpperCase(); font.pixelSize: Theme.caption; color: Theme.textMuted
                topPadding: Theme.spacing8; bottomPadding: Theme.spacing4; leftPadding: Theme.spacing12; wrapMode: Text.NoWrap
            }
            ScrollBar.vertical: AppScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
            delegate: SidebarItem {
                required property var modelData
                required property int index
                width: list.width; implicitHeight: Theme.navRow; focusPolicy: Qt.NoFocus
                label: modelData.text; iconName: modelData.icon; selected: list.currentIndex === index
                onClicked: root.execute(index)
            }
        }
        UiText { text: list.count ? qsTr("↑ ↓ to navigate · Enter to run · Esc to close") : qsTr("No matching commands"); font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true }
    }
}
