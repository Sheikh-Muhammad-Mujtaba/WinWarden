import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
// Leftovers of uninstalled apps (PLAN.md §16). Read-only: registry keys are only
// read, folders only listed; marks live in a C++ model; nothing is removed.
PageFrame {
    id: page
    required property var app
    readonly property var leftovers: app.scanner.leftovers
    readonly property var items: leftovers.items
    readonly property var kinds: ["", "folder", "registry"]
    readonly property var levels: ["", "high", "medium", "low"]
    compact: app.width < Theme.compact
    function applyFilter() {
        items.setFilter(kinds[kindFilter.currentIndex], levels[levelFilter.currentIndex], textFilter.text)
    }
    PageHeader {
        title: qsTr("Leftovers")
        description: qsTr("Find folders and registry entries that look left behind by uninstalled apps, with the reasons for each. Registry keys are only read and folders only listed; nothing is opened, changed or removed here.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Scan"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("Reads the installed-app lists (Uninstall keys and Microsoft Store apps), startup entries, services, running programs and the PATH, then compares them with folders in Program Files, ProgramData and AppData and with software registry keys. Windows, Microsoft, driver and shared-runtime names, and anything an installed app, service or running program references, are never offered. Each scan also remembers which apps are installed, so apps you uninstall later are recognised.")
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "startLeftovers"; visible: !page.leftovers.busy
                text: qsTr("Scan"); iconName: "play"; variant: "primary"
                onClicked: if (!page.leftovers.start()) page.app.notify(page.leftovers.status)
            }
            AppButton { visible: page.leftovers.busy; text: qsTr("Stop"); iconName: "square"; onClicked: page.leftovers.cancel() }
            UiText { text: page.leftovers.busy && page.leftovers.progressText ? page.leftovers.progressText : page.leftovers.status; color: Theme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        ProgressBar { visible: page.leftovers.busy; indeterminate: true; Layout.fillWidth: true; Accessible.name: qsTr("Leftovers scan progress") }
        RowLayout {
            objectName: "leftoverHistory"
            visible: page.leftovers.history.available === true
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText {
                Layout.fillWidth: true; color: Theme.textSecondary; font.pixelSize: Theme.caption
                text: qsTr("Installed-app history: %1 app names remembered since %2; %3 of them are no longer installed. Folders and keys named after those apps are listed with high confidence. Only names, publishers and dates are kept on this PC.")
                    .arg(Format.count(page.leftovers.history.recorded)).arg(page.leftovers.history.since || qsTr("today"))
                    .arg(Format.count(page.leftovers.history.gone))
            }
            AppButton {
                text: qsTr("Forget history"); size: "sm"; iconName: "trash-2"
                enabled: !page.leftovers.busy && Number(page.leftovers.history.recorded || 0) > 0
                onClicked: { const error = page.leftovers.clearHistory(); page.app.notify(error ? error : qsTr("Installed-app history cleared.")) }
            }
        }
        UiText {
            visible: !page.app.scanner.elevation.elevated
            text: qsTr("Limited mode: folders and keys that need administrator rights may be listed as unreadable in Coverage.")
            color: Theme.warning; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    EmptyState {
        visible: !page.leftovers.hasResult && !page.leftovers.busy
        Layout.fillWidth: true; iconName: "trash-2"
        title: qsTr("Nothing scanned yet")
        description: qsTr("Select Scan to look for leftovers. Results stay until you close the app and are not saved.")
    }
    ColumnLayout {
        objectName: "leftoverResults"
        visible: page.leftovers.hasResult
        Layout.fillWidth: true; spacing: Theme.spacing24
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
            columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Installed apps read"); iconName: "files"; value: Format.count(page.leftovers.summary.installedApps); subtext: qsTr("As of %1").arg(page.leftovers.asOf) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Possible leftovers"); iconName: "trash-2"; value: Format.count(page.items.totalCount); subtext: qsTr("%1 high confidence").arg(Format.count(page.items.highCount)) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Folder size"); iconName: "hard-drive"; value: Format.bytes(page.leftovers.summary.folderBytes); subtext: qsTr("Link-safe, from metadata") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Marked to remove"); iconName: "check"; value: Format.count(page.items.selectedCount); subtext: Format.bytes(page.items.selectedBytes) }
        }
        InlineBanner {
            visible: page.leftovers.summary.cancelled === true
            Layout.fillWidth: true; kind: "warning"
            text: qsTr("The scan was stopped. Places not checked are not free of leftovers.")
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Coverage"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText { text: qsTr("What was not checked is not clean. Items not offered are counted, not listed."); color: Theme.textSecondary; Layout.fillWidth: true }
            Repeater {
                model: page.leftovers.coverage
                UiText { required property var modelData; text: "%1: %2 %3".arg(modelData.label).arg(Format.count(modelData.count)).arg(Format.unit(modelData.count, modelData.unit)); color: modelData.kind === "gap" ? Theme.warning : Theme.textSecondary; Layout.fillWidth: true }
            }
            Repeater {
                model: page.leftovers.summary.gaps
                UiText { required property string modelData; text: modelData; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
            }
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Possible leftovers (%1 shown, %2)").arg(Format.count(page.items.shownCount)).arg(Format.bytes(page.items.shownBytes)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("High: what it points to is missing. Medium: its name matches an uninstall entry whose files are gone. Low: no installed app matches, but nothing shows it was left behind. Nothing is selected for you; an app can store its data in a folder that looks unfamiliar, so check Low items first.")
                color: Theme.textSecondary; Layout.fillWidth: true
            }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 3
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: kindFilter; Layout.fillWidth: true; model: [qsTr("Folders and registry"), qsTr("Folders only"), qsTr("Registry and startup only")]; currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: levelFilter; objectName: "leftoverLevel"; Layout.fillWidth: true; model: [qsTr("Any confidence"), qsTr("High"), qsTr("Medium"), qsTr("Low")]; currentIndex: 0; onActivated: page.applyFilter() }
                SearchField { id: textFilter; objectName: "leftoverText"; label: qsTr("Name or path contains"); Layout.fillWidth: true; Layout.columnSpan: page.compact ? 2 : 1; onTextChanged: page.applyFilter() }
            }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton { text: qsTr("Mark all shown High"); iconName: "check"; size: "sm"; enabled: page.items.shownCount > 0; onClicked: page.app.notify(qsTr("%1 items marked. Medium and Low are marked one by one.").arg(page.items.selectHighShown())) }
                AppButton { text: qsTr("Clear marks"); iconName: "x"; size: "sm"; enabled: page.items.selectedCount > 0; onClicked: page.items.clearSelection() }
                UiText { text: qsTr("Marked: %1 (%2 registry, %3 low confidence)").arg(Format.count(page.items.selectedCount)).arg(Format.count(page.items.selectedRegistry)).arg(Format.count(page.items.selectedLow)); color: Theme.textSecondary }
            }
            UiText { visible: leftoverList.count === 0; text: page.items.totalCount > 0 ? qsTr("No items match these filters.") : qsTr("No leftovers were found in the places checked."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: leftoverList; objectName: "leftoverItems"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing12
                ScrollBar.vertical: AppScrollBar {}
                model: page.items
                delegate: LeftoverRow { app: page.app; itemsModel: page.items; controller: page.leftovers; width: leftoverList.width - Theme.spacing16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "removeLeftovers"
                text: qsTr("Remove marked…"); iconName: "trash-2"
                enabled: page.items.selectedCount > 0 && !page.leftovers.busy && page.app.scanner.removal.supported
                onClicked: page.app.requestRemoval("leftovers")
            }
            UiText { text: qsTr("A confirmation lists every item first. Folders go to the Recycle Bin by default; each registry key is exported to a verified backup and deleted only if it still matches, and can be restored below. Every item is checked again just before it is touched (still orphaned, not used by an installed app, service, startup entry or running program). Startup entries are not removed in this version."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    Panel {
        objectName: "registryBackups"
        visible: page.app.scanner.removal.backups.length > 0
        Layout.fillWidth: true
        UiText { text: qsTr("Removed registry keys"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("Each key was exported to a verified backup before it was deleted. Restore re-creates it from that backup and never overwrites a key that exists again.")
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        Repeater {
            model: page.app.scanner.removal.backups
            ColumnLayout {
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing4
                RowLayout {
                    Layout.fillWidth: true
                    UiText { text: Format.nativePath(modelData.path); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    AppButton {
                        text: qsTr("Restore"); iconName: "rotate-ccw"; size: "sm"
                        enabled: !page.app.scanner.removal.busy
                        onClicked: restoreConfirm.ask(modelData)
                    }
                }
                UiText {
                    text: (modelData.state === "interrupted" ? qsTr("Interrupted while it was being removed; check it before restoring. ") : "") + qsTr("Backup: %1").arg(modelData.backup)
                    color: Theme.textMuted; font.pixelSize: Theme.caption; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                }
            }
        }
    }
    ConfirmDialog {
        id: restoreConfirm
        objectName: "restoreRegistryDialog"
        property var entry: ({})
        function ask(row) { entry = row; open() }
        title: qsTr("Restore registry key?")
        message: qsTr("The key is re-created from its verified backup. If a key with this name exists again, nothing is changed.")
        confirmText: qsTr("Restore"); variant: "primary"
        canConfirm: !page.app.scanner.removal.busy && !!entry.id
        UiText { text: Format.nativePath(restoreConfirm.entry.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        onConfirmed: if (!page.app.scanner.removal.restore(entry.id)) page.app.notify(page.app.scanner.removal.status)
    }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
