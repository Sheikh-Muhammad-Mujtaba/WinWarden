import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
PageFrame {
    id: page
    required property var app
    readonly property var storage: app.scanner.storage
    readonly property var drives: app.investigation.drives.filter(drive => drive.ready)
    readonly property var summary: storage.summary
    property string target: ""
    compact: app.width < Theme.compact
    PageHeader {
        title: qsTr("Storage usage")
        description: qsTr("See what takes space on a drive or folder: largest files, folders, caches and file types. Only names, sizes and dates are read; files are not opened or changed. Windows and installed programs are skipped.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("What to measure"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? 2 : 4
            columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
            AppComboBox {
                objectName: "storageDrive"
                currentIndex: -1
                Layout.fillWidth: true; Layout.columnSpan: page.compact ? 2 : 1
                label: page.drives.length ? qsTr("Choose a drive") : qsTr("No drives detected")
                model: page.drives.map(drive => [drive.root, drive.name].filter(part => !!part).join(" · "))
                enabled: page.drives.length > 0 && !page.storage.busy
                onActivated: index => page.target = page.drives[index].root
            }
            AppButton { text: qsTr("Choose folder…"); iconName: "folder"; Layout.fillWidth: page.compact; enabled: !page.storage.busy; onClicked: folderDialog.open() }
            AppButton {
                objectName: "startStorage"
                visible: !page.storage.busy
                Layout.fillWidth: page.compact
                text: qsTr("Start"); iconName: "play"; variant: "primary"
                enabled: page.target !== "" && page.app.storageReady
                onClicked: if (!page.storage.start(page.target)) page.app.notify(page.storage.status)
            }
            AppButton { visible: page.storage.busy; Layout.fillWidth: page.compact; text: qsTr("Stop"); iconName: "square"; onClicked: page.storage.cancel() }
        }
        UiText {
            text: page.target ? qsTr("Selected: %1").arg(Format.nativePath(page.target)) : qsTr("No drive or folder selected.")
            color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true
        }
        UiText { text: page.storage.status; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        UiText {
            visible: page.storage.busy
            text: qsTr("%1 files in %2 folders · %3 so far").arg(Format.count(page.summary.files)).arg(Format.count(page.summary.folders)).arg(Format.bytes(page.summary.logical))
            Layout.fillWidth: true
        }
        UiText {
            visible: !page.app.scanner.elevation.elevated
            text: qsTr("Limited mode: folders that need administrator rights can't be read, so whole-drive totals will be incomplete.")
            color: Theme.warning; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Choose a folder to measure")
        onAccepted: page.target = page.storage.pathFromUrl(selectedFolder)
    }
    EmptyState {
        visible: !page.storage.hasResult && !page.storage.busy
        Layout.fillWidth: true; iconName: "hard-drive"
        title: qsTr("Nothing measured yet")
        description: qsTr("Choose a drive or folder and select Start. Results stay until you close the app and are not saved.")
    }
    StorageViews { objectName: "storageResults"; visible: page.storage.hasResult; app: page.app; Layout.fillWidth: true }
    RowLayout {
        visible: page.storage.hasResult
        Layout.fillWidth: true
        AppButton {
            objectName: "removeStoragePicks"
            text: qsTr("Remove picked files…"); iconName: "trash-2"
            enabled: page.storage.pickedCount > 0 && !page.storage.busy && page.app.scanner.removal.supported
            onClicked: page.app.requestRemoval("storage")
        }
        AppButton { text: qsTr("Clear picks"); size: "sm"; enabled: page.storage.pickedCount > 0; onClicked: page.storage.clearPicks() }
        UiText {
            text: qsTr("%1 files picked · %2").arg(Format.count(page.storage.pickedCount)).arg(Format.bytes(page.storage.pickedBytes))
            color: Theme.textSecondary; Layout.fillWidth: true
        }
    }
    UiText {
        text: qsTr("Measuring never changes your files. Files you pick are removed only after a confirmation that lists every one; the Recycle Bin is the default and each file is checked again first. Cloud files can't be picked, and Windows, installed programs and system data are not scanned at all.")
        color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24
    }
}
