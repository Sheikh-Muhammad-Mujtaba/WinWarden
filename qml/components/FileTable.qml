import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
Panel {
    id: root
    required property var app
    property bool preview: false
    property bool compact: width < Theme.compact
    property string sortKey: "path"
    property bool descending: false
    property var selected: ({})
    readonly property var proxy: app.scanner.ui.files
    padding: Theme.spacing16
    function sort(key) { descending = sortKey === key ? !descending : false; sortKey = key; proxy.orderBy(key, descending) }
    RowLayout {
        Layout.fillWidth: true
        UiText { text: qsTr("File inventory"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        AppButton { visible: root.preview; text: qsTr("Open files"); size: "sm"; iconName: "chevron-right"; onClicked: root.app.openPage("FilesPage") }
    }
    SearchField { objectName: "fileSearch"; Layout.fillWidth: true; label: qsTr("Filter displayed files by path, format, hash or result"); text: root.proxy.query; onTextEdited: root.proxy.query = text }
    UiText { text: qsTr("%1 displayed · bounded live preview; complete observations remain in the local database.").arg(Format.count(root.proxy.count)); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true; spacing: Theme.spacing8
        AppButton { text: qsTr("Path"); iconName: root.sortKey === "path" ? (root.descending ? "arrow-down" : "arrow-up") : ""; variant: "ghost"; size: "sm"; Layout.fillWidth: true; onClicked: root.sort("path") }
        AppButton { text: qsTr("Format"); variant: "ghost"; size: "sm"; Layout.preferredWidth: Theme.spacing48 * 2; onClicked: root.sort("extension") }
        AppButton { text: qsTr("Result"); variant: "ghost"; size: "sm"; Layout.preferredWidth: Theme.spacing48 * 2; onClicked: root.sort("outcome") }
        AppButton { visible: !root.compact; text: qsTr("SHA-256"); variant: "ghost"; size: "sm"; Layout.preferredWidth: Theme.spacing48 * 3; onClicked: root.sort("sha256") }
    }
    ListView {
        id: table; objectName: "fileTable"
        Layout.fillWidth: true; Layout.preferredHeight: root.preview ? Theme.shortTableHeight : Theme.tableHeight
        clip: true; model: root.proxy; reuseItems: true
        ScrollBar.vertical: AppScrollBar {}
        add: Transition { NumberAnimation { property: "opacity"; from: Theme.reducedMotion ? 1 : Theme.half; to: 1; duration: Theme.base } }
        delegate: DataRow {
            id: row
            required property int index
            required property string path
            required property string extension
            required property string outcome
            required property string sha256
            width: table.width; selected: root.selected.path === path
            Accessible.name: path + ", " + outcome
            onClicked: { root.selected = root.proxy.get(index); table.currentIndex = index }
            contentItem: RowLayout {
                spacing: Theme.spacing8
                UiText { text: Format.nativePath(row.path); mono: true; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap
                    HoverHandler { id: pathHover }
                    Hint { visible: pathHover.hovered || row.activeFocus; text: row.path }
                }
                UiText { text: row.extension || qsTr("None"); color: Theme.textSecondary; Layout.preferredWidth: Theme.spacing48 * 2; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                UiText { text: row.outcome; color: row.outcome === "failed" ? Theme.danger : Theme.textSecondary; Layout.preferredWidth: Theme.spacing48 * 2; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                AppButton { visible: !root.compact; text: row.sha256 ? row.sha256.slice(0, 10) + "…" : qsTr("No hash"); iconName: "copy"; variant: "ghost"; size: "sm"; Layout.preferredWidth: Theme.spacing48 * 3; enabled: row.sha256 !== ""; tip: qsTr("Copy full SHA-256"); onClicked: root.app.scanner.ui.copyText(row.sha256) }
            }
        }
        EmptyState { anchors.centerIn: parent; width: parent.width - Theme.spacing48; visible: table.count === 0; iconName: "files"; title: root.proxy.query ? qsTr("No matching files") : qsTr("Your inventory starts here"); description: root.proxy.query ? qsTr("Try a different path, format or hash.") : qsTr("Choose a folder or drive, then start an inventory to see each observed file."); actionText: root.proxy.query ? qsTr("Clear filter") : ""; onActivated: root.proxy.query = "" }
        Keys.onReturnPressed: root.selected = root.proxy.get(currentIndex)
    }
    ColumnLayout {
        visible: !!root.selected.path; Layout.fillWidth: true; spacing: Theme.spacing8
        UiText { text: Format.nativePath(root.selected.path || ""); mono: true; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        UiText { text: [root.selected.hashState, root.selected.history, root.selected.reason].filter(Boolean).join(" · "); color: Theme.textSecondary; Layout.fillWidth: true }
        RowLayout {
            AppButton { text: qsTr("Copy SHA-256"); iconName: "copy"; size: "sm"; enabled: !!root.selected.sha256; onClicked: root.app.scanner.ui.copyText(root.selected.sha256) }
            AppButton { text: qsTr("Hash history"); iconName: "clock"; size: "sm"; enabled: !!root.selected.sha256; onClicked: { root.app.investigation.lookupHash(root.selected.sha256); root.app.openPage("HistoryPage") } }
            Item { Layout.fillWidth: true }
            IconButton { label: qsTr("Clear row selection"); iconName: "x"; size: "sm"; onClicked: root.selected = ({}) }
        }
    }
}
