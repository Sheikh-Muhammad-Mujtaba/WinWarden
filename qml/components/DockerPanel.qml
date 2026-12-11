import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// Docker section of Storage & caches: containers, images, volumes and unused build
// cache from the Docker CLI. Listing is read-only; removal needs a confirmation that
// lists every item and an explicit "can't be undone" acknowledgement.
Panel {
    id: root
    required property var app
    readonly property var docker: app.scanner.docker
    readonly property var items: docker.items
    readonly property bool ready: docker.state === "ready" || docker.state === "removing"
    readonly property var kindLabels: ({ container: qsTr("Container"), image: qsTr("Image"), volume: qsTr("Volume"), build_cache: qsTr("Build cache") })

    UiText { text: qsTr("Docker"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
    UiText {
        text: qsTr("Containers, images, volumes and build cache that Docker Desktop stores in its virtual disk. Nothing is selected for you. Removal goes through Docker itself and can't be undone; Docker refuses anything a container still uses.")
        color: Theme.textSecondary; Layout.fillWidth: true
    }
    RowLayout {
        Layout.fillWidth: true
        AppButton {
            objectName: "checkDocker"
            text: root.docker.state === "idle" ? qsTr("Check Docker") : qsTr("Check again")
            iconName: "refresh-cw"
            enabled: !root.docker.busy
            onClicked: root.docker.refresh()
        }
        UiText { text: root.docker.status; color: Theme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    }
    ProgressBar { visible: root.docker.busy; indeterminate: true; Layout.fillWidth: true; Accessible.name: qsTr("Docker progress") }
    InlineBanner {
        visible: root.docker.state === "not_running" || root.docker.state === "failed"
        Layout.fillWidth: true; kind: "warning"; text: root.docker.status
    }
    InlineBanner {
        visible: root.docker.gaps.length > 0
        Layout.fillWidth: true; kind: "warning"
        text: qsTr("Some lists could not be read, so totals are incomplete: %1").arg(root.docker.gaps.join("; "))
    }
    ColumnLayout {
        visible: root.ready
        Layout.fillWidth: true; spacing: Theme.spacing12
        UiText {
            text: qsTr("Docker %1 · %2 can be removed (running containers excluded) · selected: %3 items, %4")
                .arg(root.docker.serverVersion).arg(Format.bytes(root.items.reclaimableBytes))
                .arg(Format.count(root.items.selectedCount)).arg(Format.bytes(root.items.selectedBytes))
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { size: "sm"; iconName: "check"; text: qsTr("Stopped containers"); onClicked: root.app.notify(qsTr("%1 selected").arg(root.items.selectKind("container", false))) }
            AppButton { size: "sm"; iconName: "check"; text: qsTr("Unused images"); onClicked: root.app.notify(qsTr("%1 selected").arg(root.items.selectKind("image", true))) }
            AppButton { size: "sm"; iconName: "check"; text: qsTr("All images"); onClicked: root.app.notify(qsTr("%1 selected").arg(root.items.selectKind("image", false))) }
            AppButton { size: "sm"; iconName: "check"; text: qsTr("Unused volumes"); onClicked: root.app.notify(qsTr("%1 selected").arg(root.items.selectKind("volume", true))) }
            AppButton { size: "sm"; iconName: "check"; text: qsTr("Build cache"); onClicked: root.app.notify(qsTr("%1 selected").arg(root.items.selectKind("build_cache", false))) }
            AppButton { size: "sm"; iconName: "x"; text: qsTr("Clear selection"); enabled: root.items.selectedCount > 0; onClicked: root.items.clearSelection() }
        }
        UiText { visible: dockerList.count === 0; text: qsTr("Docker has no containers, images, volumes or build cache."); color: Theme.textSecondary; Layout.fillWidth: true }
        ListView {
            id: dockerList; objectName: "dockerItems"
            visible: count > 0; clip: true; reuseItems: false
            Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.tableHeight * 1.5)
            spacing: Theme.spacing8
            ScrollBar.vertical: AppScrollBar {}
            model: root.items
            delegate: Column {
                id: row
                required property int index
                required property string kind
                required property string name
                required property string detail
                required property var bytes
                required property bool sizeKnown
                required property string blocked
                required property bool selected
                required property bool selectable
                width: dockerList.width - Theme.spacing16
                spacing: Theme.spacing4
                RowLayout {
                    width: parent.width; spacing: Theme.spacing8
                    AppCheckBox {
                        enabled: row.selectable || row.selected
                        checked: row.selected
                        Accessible.name: qsTr("Select %1").arg(row.name)
                        onToggled: {
                            const refusal = root.items.setSelected(row.index, checked)
                            if (refusal) { checked = Qt.binding(() => row.selected); root.app.notify(refusal) }
                        }
                    }
                    Badge { text: root.kindLabels[row.kind] || row.kind; kind: "info" }
                    UiText { text: row.name; font.weight: Theme.medium; elide: Text.ElideMiddle; Layout.fillWidth: true }
                    UiText { text: row.sizeKnown ? Format.bytes(row.bytes) : qsTr("size unknown"); font.weight: Theme.medium }
                }
                UiText { text: row.detail; color: Theme.textSecondary; font.pixelSize: Theme.caption; width: parent.width; wrapMode: Text.Wrap }
                UiText { visible: row.blocked !== ""; text: row.blocked; color: Theme.warning; font.pixelSize: Theme.caption; width: parent.width; wrapMode: Text.Wrap }
                Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "removeDocker"
                text: qsTr("Remove selected…"); iconName: "trash-2"; variant: "danger"
                enabled: root.items.selectedCount > 0 && !root.docker.busy
                onClicked: { confirm.entries = root.items.selectedSummary(); acknowledge.checked = false; confirm.open() }
            }
            UiText {
                text: qsTr("Each item is checked against Docker again just before it is removed; anything that changed, started or disappeared is skipped.")
                color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
            }
        }
        Repeater {
            model: root.docker.results
            delegate: UiText {
                required property var modelData
                text: qsTr("%1 %2: %3. %4").arg(modelData.kind).arg(modelData.name).arg(modelData.outcome).arg(modelData.reason)
                color: modelData.outcome === "removed" ? Theme.textSecondary : Theme.warning
                font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.Wrap
            }
        }
    }
    ConfirmDialog {
        id: confirm
        property var entries: []
        readonly property real total: entries.reduce((sum, e) => sum + Number(e.bytes), 0)
        title: qsTr("Remove %1 Docker items?").arg(entries.length)
        message: qsTr("%1 items, %2 in total. Docker deletes them permanently; there is no Recycle Bin. Images can be pulled or built again; data in a removed volume is gone.")
            .arg(entries.length).arg(Format.bytes(total))
        confirmText: qsTr("Remove permanently")
        canConfirm: acknowledge.checked
        ListView {
            Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.tableHeight)
            clip: true; model: confirm.entries
            ScrollBar.vertical: AppScrollBar {}
            delegate: UiText {
                required property var modelData
                width: ListView.view.width - Theme.spacing16
                text: qsTr("%1 · %2 · %3").arg(modelData.kind).arg(modelData.name).arg(modelData.sizeKnown ? Format.bytes(modelData.bytes) : qsTr("size unknown"))
                elide: Text.ElideMiddle
            }
        }
        AppCheckBox { id: acknowledge; objectName: "dockerAcknowledge"; text: qsTr("I understand this can't be undone"); Layout.fillWidth: true }
        onConfirmed: if (!root.docker.removeSelected(acknowledge.checked)) root.app.notify(root.docker.status)
    }
}
