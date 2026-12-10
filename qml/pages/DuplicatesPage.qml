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
    readonly property var dupes: app.scanner.duplicates
    readonly property var drives: app.investigation.drives.filter(drive => drive.ready)
    readonly property var fixedDrives: drives.filter(drive => drive.kind === "Fixed")
    property int mode: 0  // 0 folder, 1 drive, 2 all fixed drives
    property string folder: ""
    property string drive: ""
    readonly property var roots: mode === 0 ? (folder ? [folder] : []) : mode === 1 ? (drive ? [drive] : []) : fixedDrives.map(d => d.root)
    compact: app.width < Theme.compact
    function applyFilter() {
        dupes.setFilter(driveFilter.currentIndex > 0 ? dupes.drives[driveFilter.currentIndex - 1] : "",
                        folderFilter.text, extensionFilter.text, [0, 1, 10, 100, 1024][sizeFilter.currentIndex] || 0)
    }
    PageHeader {
        title: qsTr("Duplicates")
        description: qsTr("Find files with identical contents. Nothing is removed here: you choose which copies to keep, and removal comes in a later update behind a confirmation.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Where to look"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        SegmentedControl { options: [qsTr("A folder"), qsTr("A drive"), qsTr("All fixed drives")]; currentIndex: page.mode; enabled: !page.dupes.busy; onActivated: index => page.mode = index }
        RowLayout {
            visible: page.mode === 0; Layout.fillWidth: true
            AppButton { text: qsTr("Choose folder…"); iconName: "folder"; enabled: !page.dupes.busy; onClicked: folderDialog.open() }
            UiText { text: page.folder ? Format.nativePath(page.folder) : qsTr("No folder selected."); color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        }
        AppComboBox {
            visible: page.mode === 1; Layout.fillWidth: true; currentIndex: -1
            label: page.drives.length ? qsTr("Choose a drive") : qsTr("No drives detected")
            model: page.drives.map(d => [d.root, d.name].filter(part => !!part).join(" · "))
            enabled: page.drives.length > 0 && !page.dupes.busy
            onActivated: index => page.drive = page.drives[index].root
        }
        UiText {
            visible: page.mode === 2; Layout.fillWidth: true; color: Theme.textSecondary
            text: page.fixedDrives.length ? qsTr("Fixed drives: %1").arg(page.fixedDrives.map(d => d.root).join(", ")) : qsTr("No fixed drives detected.")
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "startDuplicates"; visible: !page.dupes.busy
                text: qsTr("Start"); iconName: "play"; variant: "primary"
                enabled: page.roots.length > 0 && page.app.storageReady
                onClicked: if (!page.dupes.start(page.roots)) page.app.notify(page.dupes.status)
            }
            AppButton { visible: page.dupes.busy; text: qsTr("Stop"); iconName: "square"; onClicked: page.dupes.cancel() }
            UiText { text: page.dupes.busy ? page.dupes.progressText : page.dupes.status; color: Theme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        ProgressBar {
            visible: page.dupes.busy; Layout.fillWidth: true
            indeterminate: page.dupes.progress < 0; value: Math.max(0, page.dupes.progress)
            Accessible.name: qsTr("Duplicate search progress")
        }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Skip these"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Identical files in these places are normal and often needed. Skipped items are counted under Coverage."); color: Theme.textSecondary; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Secrets and settings (.env, keys, certificates, credentials)"); checked: page.dupes.excludeSecrets; enabled: !page.dupes.busy; onToggled: page.dupes.excludeSecrets = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Dependency and build folders (node_modules, venv, __pycache__, target…)"); checked: page.dupes.excludeDependencies; enabled: !page.dupes.busy; onToggled: page.dupes.excludeDependencies = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Whole code projects (folders with .git, package.json, *.sln…)"); checked: page.dupes.excludeProjects; enabled: !page.dupes.busy; onToggled: page.dupes.excludeProjects = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Windows, Program Files, AppData and tool folders (.git, .vscode…)"); checked: page.dupes.excludeToolData; enabled: !page.dupes.busy; onToggled: page.dupes.excludeToolData = checked; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            UiText { text: qsTr("Ignore files smaller than"); Layout.fillWidth: true }
            AppComboBox {
                readonly property var sizes: [64, 1024, 10240, 102400]
                implicitWidth: Theme.statMin
                model: ["64 KiB", "1 MiB", "10 MiB", "100 MiB"]
                currentIndex: Math.max(0, sizes.indexOf(page.dupes.minimumKiB))
                enabled: !page.dupes.busy
                onActivated: index => page.dupes.minimumKiB = sizes[index]
            }
        }
    }
    FolderDialog { id: folderDialog; title: qsTr("Choose a folder to search"); onAccepted: page.folder = page.dupes.pathFromUrl(selectedFolder) }
    FolderDialog { id: preferredDialog; title: qsTr("Choose a preferred folder"); onAccepted: page.dupes.addPreferredFolder(page.dupes.pathFromUrl(selectedFolder)) }
    EmptyState {
        visible: !page.dupes.hasResult && !page.dupes.busy
        Layout.fillWidth: true; iconName: "copy"
        title: qsTr("No search yet")
        description: qsTr("Choose where to look and select Start. Results stay until you close the app and are not saved.")
    }
    ColumnLayout {
        objectName: "duplicateResults"
        visible: page.dupes.hasResult
        Layout.fillWidth: true; spacing: Theme.spacing24
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
            columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Groups"); iconName: "copy"; value: Format.count(page.dupes.summary.groups); subtext: qsTr("As of %1").arg(page.dupes.asOf) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Files in groups"); iconName: "files"; value: Format.count(page.dupes.summary.files); subtext: qsTr("Identical contents (SHA-256)") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Could be freed"); iconName: "hard-drive"; value: Format.bytes(page.dupes.summary.wasted); subtext: qsTr("Estimate, keeping one copy each") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Marked to remove"); iconName: "trash-2"; value: Format.count(page.dupes.summary.selectedFiles); subtext: Format.bytes(page.dupes.summary.selectedBytes) }
        }
        Panel {
            Layout.fillWidth: true
            visible: page.dupes.coverage.length > 0 || page.dupes.problems.length > 0
            UiText { text: qsTr("Coverage"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText { text: qsTr("Skipped and unreadable items were not compared; they are not unique."); color: Theme.textSecondary; Layout.fillWidth: true }
            Repeater {
                model: page.dupes.coverage
                UiText { required property var modelData; text: "%1: %2 %3".arg(modelData.label).arg(Format.count(modelData.count)).arg(Format.unit(modelData.count, modelData.unit)); color: modelData.kind === "gap" ? Theme.warning : Theme.textSecondary; Layout.fillWidth: true }
            }
            ListView {
                id: problemList
                visible: count > 0; clip: true
                Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
                ScrollBar.vertical: AppScrollBar {}
                model: page.dupes.problems
                delegate: UiText { required property var modelData; width: problemList.width - Theme.spacing16; text: modelData; mono: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere }
            }
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Smart select"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText { text: qsTr("Marks copies to remove in the groups shown, keeping one copy each. Nothing is removed. Copies in protected places or with a finding to review are never marked."); color: Theme.textSecondary; Layout.fillWidth: true }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 1 : 3
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: strategy; objectName: "duplicateStrategy"; Layout.fillWidth: true; model: page.dupes.strategies; currentIndex: 0 }
                AppButton { text: qsTr("Apply"); iconName: "check"; variant: "primary"; enabled: !page.dupes.busy && page.dupes.summary.shown > 0; onClicked: page.dupes.smartSelect(strategy.currentIndex) }
                AppButton { text: qsTr("Clear marks"); iconName: "x"; enabled: page.dupes.summary.selectedFiles > 0; onClicked: page.dupes.clearSelection() }
            }
            UiText { text: qsTr("Tip: copying a file often keeps its modified time and resets its created time, so the newest copy is not always the original. Ties are broken by modified time, created time, preferred folder, shorter path, then name."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                UiText { text: qsTr("Preferred folders (used by \"Keep the copy in a preferred folder\")"); Layout.fillWidth: true }
                AppButton { text: qsTr("Add…"); iconName: "folder"; size: "sm"; onClicked: preferredDialog.open() }
            }
            Repeater {
                model: page.dupes.preferredFolders
                RowLayout {
                    required property string modelData
                    required property int index
                    Layout.fillWidth: true
                    UiText { text: (index + 1) + ". " + modelData; mono: true; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
                    IconButton { size: "sm"; iconName: "x"; label: qsTr("Remove preferred folder"); onClicked: page.dupes.removePreferredFolder(index) }
                }
            }
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Groups (%1 shown)").arg(Format.count(page.dupes.summary.shown)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 4
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: driveFilter; Layout.fillWidth: true; model: [qsTr("All drives")].concat(page.dupes.drives); currentIndex: 0; onActivated: page.applyFilter() }
                SearchField { id: folderFilter; objectName: "duplicateFolderFilter"; label: qsTr("Folder contains"); Layout.fillWidth: true; onTextChanged: page.applyFilter() }
                AppTextField { id: extensionFilter; label: qsTr("Extension, e.g. .mp4"); maximumLength: 16; Layout.fillWidth: true; onTextChanged: page.applyFilter() }
                AppComboBox { id: sizeFilter; Layout.fillWidth: true; model: [qsTr("Any size"), qsTr("1 MiB or more"), qsTr("10 MiB or more"), qsTr("100 MiB or more"), qsTr("1 GiB or more")]; currentIndex: 0; onActivated: page.applyFilter() }
            }
            UiText { visible: groupList.count === 0; text: page.dupes.summary.groups > 0 ? qsTr("No groups match these filters.") : qsTr("No duplicates were found in the places checked."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: groupList; objectName: "duplicateGroups"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing12
                ScrollBar.vertical: AppScrollBar {}
                model: page.dupes.groups
                delegate: DuplicateGroupCard { app: page.app; width: groupList.width - Theme.spacing16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "removeDuplicates"
                text: qsTr("Remove marked copies…"); iconName: "trash-2"
                enabled: page.dupes.summary.selectedFiles > 0 && !page.dupes.busy && page.app.scanner.removal.supported
                onClicked: page.app.requestRemoval("duplicates")
            }
            UiText { text: qsTr("A confirmation lists every file first; the Recycle Bin is the default. Right before each copy is removed it is checked again and compared byte for byte with the kept copy; any difference skips it."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
