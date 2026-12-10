import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
// node_modules and other regenerable dependency folders (PLAN.md §11). Read-only:
// the search reads directory metadata; marks live in a C++ model; nothing is removed.
PageFrame {
    id: page
    required property var app
    readonly property var deps: app.scanner.dependencies
    readonly property var folders: deps.folders
    readonly property var drives: app.investigation.drives.filter(drive => drive.ready)
    readonly property var fixedDrives: drives.filter(drive => drive.kind === "Fixed")
    property int mode: 0  // 0 folder, 1 drive, 2 all fixed drives
    property string folder: ""
    property string drive: ""
    readonly property var roots: mode === 0 ? (folder ? [folder] : []) : mode === 1 ? (drive ? [drive] : []) : fixedDrives.map(d => d.root)
    readonly property var ages: [0, 30, 90, 180, 365]
    readonly property var sizes: [0, 10, 100, 500, 1024]
    readonly property var kinds: ["", "node_modules", "extras"]
    compact: app.width < Theme.compact
    function applyFilter() {
        folders.setFilter(driveFilter.currentIndex > 0 ? folders.drives[driveFilter.currentIndex - 1] : "", textFilter.text,
                          ages[ageFilter.currentIndex], sizes[sizeFilter.currentIndex], kinds[kindFilter.currentIndex])
    }
    PageHeader {
        title: qsTr("node_modules")
        description: qsTr("Find node_modules and other dependency folders that package managers re-create. Only folder names, sizes and dates are read; nothing is opened or removed here.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Where to look"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        SegmentedControl { options: [qsTr("A folder"), qsTr("A drive"), qsTr("All fixed drives")]; currentIndex: page.mode; enabled: !page.deps.busy; onActivated: index => page.mode = index }
        RowLayout {
            visible: page.mode === 0; Layout.fillWidth: true
            AppButton { text: qsTr("Choose folder…"); iconName: "folder"; enabled: !page.deps.busy; onClicked: folderDialog.open() }
            UiText { text: page.folder ? Format.nativePath(page.folder) : qsTr("No folder selected."); color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        }
        AppComboBox {
            visible: page.mode === 1; Layout.fillWidth: true; currentIndex: -1
            label: page.drives.length ? qsTr("Choose a drive") : qsTr("No drives detected")
            model: page.drives.map(d => [d.root, d.name].filter(part => !!part).join(" · "))
            enabled: page.drives.length > 0 && !page.deps.busy
            onActivated: index => page.drive = page.drives[index].root
        }
        UiText {
            visible: page.mode === 2; Layout.fillWidth: true; color: Theme.textSecondary
            text: page.fixedDrives.length ? qsTr("Fixed drives: %1").arg(page.fixedDrives.map(d => d.root).join(", ")) : qsTr("No fixed drives detected.")
        }
        ToggleSwitch {
            objectName: "includeExtras"
            Layout.fillWidth: true
            text: qsTr("Also find build and tool caches")
            checked: page.deps.includeExtras; enabled: !page.deps.busy
            onToggled: page.deps.includeExtras = checked
        }
        UiText {
            text: qsTr("Off by default: .next, .nuxt, .turbo, .parcel-cache, __pycache__, .pytest_cache and .mypy_cache.")
            color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "startDependencies"; visible: !page.deps.busy
                text: qsTr("Start"); iconName: "play"; variant: "primary"
                enabled: page.roots.length > 0
                onClicked: if (!page.deps.start(page.roots)) page.app.notify(page.deps.status)
            }
            AppButton { visible: page.deps.busy; text: qsTr("Stop"); iconName: "square"; onClicked: page.deps.cancel() }
            UiText { text: page.deps.busy ? page.deps.progressText : page.deps.status; color: Theme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        ProgressBar { visible: page.deps.busy; indeterminate: true; Layout.fillWidth: true; Accessible.name: qsTr("Dependency folder search progress") }
        UiText {
            text: qsTr("The search stops at the first dependency folder on each path, so node_modules nested inside another are part of it. Junctions and symbolic links (used by pnpm and Yarn workspaces) are never followed, and each hard-linked file is counted once.")
            color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    FolderDialog { id: folderDialog; title: qsTr("Choose a folder to search"); onAccepted: page.folder = page.deps.pathFromUrl(selectedFolder) }
    EmptyState {
        visible: !page.deps.hasResult && !page.deps.busy
        Layout.fillWidth: true; iconName: "folder"
        title: qsTr("No search yet")
        description: qsTr("Choose where to look and select Start. Results stay until you close the app and are not saved.")
    }
    ColumnLayout {
        objectName: "dependencyResults"
        visible: page.deps.hasResult
        Layout.fillWidth: true; spacing: Theme.spacing24
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
            columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Folders found"); iconName: "folder"; value: Format.count(page.folders.totalCount); subtext: qsTr("As of %1").arg(page.deps.asOf) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Total size"); iconName: "hard-drive"; value: Format.bytes(page.deps.summary.uniqueBytes); subtext: qsTr("Hard-linked files counted once") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Without a lockfile"); iconName: "triangle-alert"; value: Format.count(page.deps.summary.noLockfile); subtext: qsTr("Reinstall may differ") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Marked to remove"); iconName: "trash-2"; value: Format.count(page.folders.selectedCount); subtext: Format.bytes(page.folders.selectedBytes) }
        }
        InlineBanner {
            visible: (page.deps.summary.partial || 0) > 0 || page.deps.summary.cancelled === true
            Layout.fillWidth: true; kind: "warning"
            text: page.deps.summary.cancelled === true
                ? qsTr("The search was stopped. Places not searched are not free of dependency folders, and sizes may be incomplete.")
                : qsTr("%1 folders were only partly measured; their sizes are lower bounds. See Coverage.").arg(Format.count(page.deps.summary.partial))
        }
        Panel {
            Layout.fillWidth: true
            visible: page.deps.coverage.length > 0 || page.deps.problems.length > 0
            UiText { text: qsTr("Coverage"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText { text: qsTr("Folders that could not be searched may still hold dependency folders; they are not clean."); color: Theme.textSecondary; Layout.fillWidth: true }
            Repeater {
                model: page.deps.coverage
                UiText { required property var modelData; text: "%1: %2 %3".arg(modelData.label).arg(Format.count(modelData.count)).arg(Format.unit(modelData.count, modelData.unit)); color: modelData.kind === "gap" ? Theme.warning : Theme.textSecondary; Layout.fillWidth: true }
            }
            ListView {
                id: problemList
                visible: count > 0; clip: true
                Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
                ScrollBar.vertical: AppScrollBar {}
                model: page.deps.problems
                delegate: UiText { required property var modelData; width: problemList.width - Theme.spacing16; text: modelData; mono: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere }
            }
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Dependency folders (%1 shown, %2)").arg(Format.count(page.folders.shownCount)).arg(Format.bytes(page.folders.shownBytes)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("These folders are re-created by npm install, npm ci, yarn, pnpm install or bun install (and build tools for caches). Without a lockfile a reinstall may pick different versions. Nothing is selected for you; folders of installed apps can't be selected.")
                color: Theme.textSecondary; Layout.fillWidth: true
            }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 3
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: driveFilter; Layout.fillWidth: true; model: [qsTr("All drives")].concat(page.folders.drives); currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: kindFilter; Layout.fillWidth: true; model: [qsTr("All kinds"), qsTr("node_modules only"), qsTr("Build and tool caches")]; currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: ageFilter; objectName: "dependencyAge"; Layout.fillWidth: true; model: [qsTr("Any age"), qsTr("Not changed in 30 days"), qsTr("Not changed in 90 days"), qsTr("Not changed in 180 days"), qsTr("Not changed in a year")]; currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: sizeFilter; Layout.fillWidth: true; model: [qsTr("Any size"), qsTr("10 MiB or more"), qsTr("100 MiB or more"), qsTr("500 MiB or more"), qsTr("1 GiB or more")]; currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: sortOrder; objectName: "dependencySort"; Layout.fillWidth: true; model: [qsTr("Largest first"), qsTr("Least recently changed first"), qsTr("By path")]; currentIndex: 0; onActivated: index => page.folders.setSort(index) }
                SearchField { id: textFilter; objectName: "dependencyText"; label: qsTr("Path contains"); Layout.fillWidth: true; onTextChanged: page.applyFilter() }
            }
            UiText { text: qsTr("Last changed is the newest of the folder's own time, the newest entry inside, package.json and the lockfile. Windows does not reliably record when files were last read, so last use is not shown."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton { text: qsTr("Mark all shown"); iconName: "check"; size: "sm"; enabled: page.folders.shownCount > 0; onClicked: page.app.notify(qsTr("%1 folders marked. Folders outside a project are marked one by one.").arg(page.folders.selectAllShown())) }
                AppButton { text: qsTr("Clear marks"); iconName: "x"; size: "sm"; enabled: page.folders.selectedCount > 0; onClicked: page.folders.clearSelection() }
            }
            UiText { visible: folderList.count === 0; text: page.folders.totalCount > 0 ? qsTr("No folders match these filters.") : qsTr("No dependency folders were found in the places searched."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: folderList; objectName: "dependencyFolders"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing12
                ScrollBar.vertical: AppScrollBar {}
                model: page.folders
                delegate: DependencyFolderRow { app: page.app; foldersModel: page.folders; controller: page.deps; width: folderList.width - Theme.spacing16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton {
                objectName: "removeDependencies"
                text: qsTr("Remove marked folders…"); iconName: "trash-2"
                enabled: page.folders.selectedCount > 0 && !page.deps.busy && page.app.scanner.removal.supported
                onClicked: page.app.requestRemoval("dependencies")
            }
            UiText { text: qsTr("A confirmation lists every folder first. Junctions and links inside are removed as links, never followed, and nothing outside the folder is touched. Re-create a removed folder with the project's install command."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
