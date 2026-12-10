import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
// Malicious / obfuscated package scanner (PLAN.md section 10). Static and read-only: package
// files are read as text within size limits; nothing is run, installed, removed or looked up
// online. Findings (medium and above) also appear on the Findings page, where a single file can
// be quarantined through the response service.
PageFrame {
    id: page
    required property var app
    readonly property var scanner: app.scanner.packages
    readonly property var rows: scanner.packages
    readonly property var drives: app.investigation.drives.filter(drive => drive.ready)
    readonly property var fixedDrives: drives.filter(drive => drive.kind === "Fixed")
    property int mode: 0  // 0 folder, 1 drive, 2 all fixed drives
    property string folder: ""
    property string drive: ""
    readonly property var roots: mode === 0 ? (folder ? [folder] : []) : mode === 1 ? (drive ? [drive] : []) : fixedDrives.map(d => d.root)
    readonly property var ecosystems: ["", "npm", "python", "editor"]
    readonly property var levels: ["", "ioc", "review", "low"]
    compact: app.width < Theme.compact
    function applyFilter() {
        rows.setFilter(ecosystems[ecosystemFilter.currentIndex], levels[levelFilter.currentIndex], textFilter.text, installOnly.checked)
    }
    PageHeader {
        title: qsTr("Packages")
        description: qsTr("Statically check installed npm packages, Python packages and editor extensions for install-time execution, decode-then-run code and other review signals. Files are read as text only; nothing is run, installed, removed or looked up online.")
        Layout.fillWidth: true
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Where to look"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        SegmentedControl { options: [qsTr("A folder"), qsTr("A drive"), qsTr("All fixed drives")]; currentIndex: page.mode; enabled: !page.scanner.busy; onActivated: index => page.mode = index }
        RowLayout {
            visible: page.mode === 0; Layout.fillWidth: true
            AppButton { text: qsTr("Choose folder…"); iconName: "folder"; enabled: !page.scanner.busy; onClicked: folderDialog.open() }
            UiText { text: page.folder ? Format.nativePath(page.folder) : qsTr("No folder selected."); color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        }
        AppComboBox {
            visible: page.mode === 1; Layout.fillWidth: true; currentIndex: -1
            label: page.drives.length ? qsTr("Choose a drive") : qsTr("No drives detected")
            model: page.drives.map(d => [d.root, d.name].filter(part => !!part).join(" · "))
            enabled: page.drives.length > 0 && !page.scanner.busy
            onActivated: index => page.drive = page.drives[index].root
        }
        UiText {
            visible: page.mode === 2; Layout.fillWidth: true; color: Theme.textSecondary
            text: page.fixedDrives.length ? qsTr("Fixed drives: %1").arg(page.fixedDrives.map(d => d.root).join(", ")) : qsTr("No fixed drives detected.")
        }
        ToggleSwitch { objectName: "includeNpm"; Layout.fillWidth: true; text: qsTr("npm packages (node_modules) and project install scripts"); checked: page.scanner.includeNpm; enabled: !page.scanner.busy; onToggled: page.scanner.includeNpm = checked }
        ToggleSwitch { objectName: "includePython"; Layout.fillWidth: true; text: qsTr("Python packages (site-packages)"); checked: page.scanner.includePython; enabled: !page.scanner.busy; onToggled: page.scanner.includePython = checked }
        ToggleSwitch { objectName: "includeEditors"; Layout.fillWidth: true; text: qsTr("VS Code and Cursor extensions"); checked: page.scanner.includeEditors; enabled: !page.scanner.busy; onToggled: page.scanner.includeEditors = checked }
        ColumnLayout {
            Layout.fillWidth: true; spacing: Theme.spacing8
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton {
                    objectName: "startPackages"; visible: !page.scanner.busy
                    text: qsTr("Scan packages"); iconName: "play"; variant: "primary"
                    enabled: page.roots.length > 0
                    onClicked: if (!page.scanner.start(page.roots)) page.app.notify(page.scanner.status)
                }
                AppButton { visible: page.scanner.busy; text: qsTr("Stop"); iconName: "square"; onClicked: page.scanner.cancel() }
            }
            UiText {
                text: page.scanner.busy ? page.scanner.progressText : page.scanner.status
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
        ProgressBar { visible: page.scanner.busy; indeterminate: true; Layout.fillWidth: true; Accessible.name: qsTr("Package scan progress") }
        UiText {
            text: qsTr("Source files up to 1 MiB are read (at most 300 per package). Encoded text may be decoded in memory for display only and is never written or run. Wheels, .vsix archives, global package stores and compiled or binary files are not opened. Junctions and symbolic links are not followed.")
            color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
        }
    }
    FolderDialog { id: folderDialog; title: qsTr("Choose a folder to scan"); onAccepted: page.folder = page.scanner.pathFromUrl(selectedFolder) }
    InlineBanner {
        objectName: "iocBanner"
        Layout.fillWidth: true
        kind: page.scanner.ioc.error ? "danger" : page.scanner.ioc.synthetic ? "warning" : "info"
        text: page.scanner.ioc.error
            ? qsTr("The offline package list could not be loaded: %1. Only the heuristic rules ran.").arg(page.scanner.ioc.error)
            : page.scanner.ioc.synthetic
                ? qsTr("The bundled offline list holds %1 synthetic test entries (as of %2) and detects nothing in the wild. Results are heuristic signals that need review. See docs/PACKAGE_SCANNER.md to load a published list.").arg(page.scanner.ioc.entries).arg(page.scanner.ioc.asOf)
                : qsTr("Offline known-malicious list: %1 entries as of %2 (%3, license %4). It is matched by exact name and version; nothing is looked up online.").arg(page.scanner.ioc.entries).arg(page.scanner.ioc.asOf).arg(page.scanner.ioc.source).arg(page.scanner.ioc.license)
    }
    EmptyState {
        visible: !page.scanner.hasResult && !page.scanner.busy
        Layout.fillWidth: true; iconName: "shield-check"
        title: qsTr("No package scan yet")
        description: qsTr("Choose where to look and select Scan packages. Results stay until you close the app; findings are also saved in the local database.")
    }
    ColumnLayout {
        objectName: "packageResults"
        visible: page.scanner.hasResult
        Layout.fillWidth: true; spacing: Theme.spacing24
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? Theme.compactColumns : Theme.wideColumns + 1
            columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Packages read"); iconName: "archive"; value: Format.count(page.scanner.summary.scanned); subtext: qsTr("As of %1").arg(page.scanner.asOf) }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Needs review"); iconName: "triangle-alert"; value: Format.count(page.scanner.summary.review); subtext: qsTr("Static signals, not verdicts") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Offline list matches"); iconName: "shield"; value: Format.count(page.scanner.summary.high); subtext: qsTr("Exact name and version") }
            StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("With install scripts"); iconName: "play"; value: Format.count(page.scanner.summary.installScripts); subtext: qsTr("Most are routine") }
        }
        InlineBanner {
            visible: (page.scanner.summary.gaps || 0) > 0 || page.scanner.summary.cancelled === true
            Layout.fillWidth: true; kind: "warning"
            text: page.scanner.summary.cancelled === true
                ? qsTr("The scan was stopped. Packages not read are not clean.")
                : qsTr("Some files, packages or folders were not read (%1). Unread items are coverage gaps, not clean results. See Coverage.").arg(Format.count(page.scanner.summary.gaps))
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Coverage"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                Layout.fillWidth: true; color: Theme.textSecondary
                text: qsTr("Read %1 files (%2) in %3 npm packages, %4 Python packages and %5 editor extensions; %6 project manifests checked.")
                    .arg(Format.count(page.scanner.summary.files)).arg(Format.bytes(page.scanner.summary.bytes)).arg(Format.count(page.scanner.summary.npm))
                    .arg(Format.count(page.scanner.summary.python)).arg(Format.count(page.scanner.summary.editors)).arg(Format.count(page.scanner.summary.projects))
            }
            Repeater {
                model: page.scanner.coverage
                UiText { required property var modelData; text: "%1: %2 %3".arg(modelData.label).arg(Format.count(modelData.count)).arg(Format.unit(modelData.count, modelData.unit)); color: modelData.kind === "gap" ? Theme.warning : Theme.textSecondary; Layout.fillWidth: true }
            }
            ListView {
                id: problemList
                visible: count > 0; clip: true
                Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
                ScrollBar.vertical: AppScrollBar {}
                model: page.scanner.problems
                delegate: UiText { required property var modelData; width: problemList.width - Theme.spacing16; text: modelData; mono: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere }
            }
        }
        Panel {
            Layout.fillWidth: true
            UiText { text: qsTr("Flagged packages (%1 shown of %2)").arg(Format.count(page.rows.shownCount)).arg(Format.count(page.rows.totalCount)); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            UiText {
                text: qsTr("Every row names the rule and the evidence. Heuristic rows are \"needs review\": minified or obfuscated code, install scripts and similar names are common in legitimate packages. Only an exact match in the offline list is labelled as a match. Rows with medium signals also appear in Findings, where one file at a time can be quarantined. To remove a package, use your package manager (this app never runs one) and rotate any credentials it could read.")
                color: Theme.textSecondary; Layout.fillWidth: true
            }
            GridLayout {
                Layout.fillWidth: true; columns: page.compact ? 2 : 3
                columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
                AppComboBox { id: ecosystemFilter; objectName: "packageEcosystem"; Layout.fillWidth: true; model: [qsTr("All kinds"), qsTr("npm"), qsTr("Python"), qsTr("Editor extensions")]; currentIndex: 0; onActivated: page.applyFilter() }
                AppComboBox { id: levelFilter; objectName: "packageLevel"; Layout.fillWidth: true; model: [qsTr("All results"), qsTr("Offline list matches"), qsTr("Needs review"), qsTr("Weak signals only")]; currentIndex: 0; onActivated: page.applyFilter() }
                SearchField { id: textFilter; objectName: "packageText"; label: qsTr("Name or path contains"); Layout.fillWidth: true; onTextChanged: page.applyFilter() }
            }
            ToggleSwitch { id: installOnly; objectName: "packageInstallOnly"; Layout.fillWidth: true; text: qsTr("Only packages with install scripts"); onToggled: page.applyFilter() }
            UiText { visible: packageList.count === 0; text: page.rows.totalCount > 0 ? qsTr("No packages match these filters.") : qsTr("No signals were found in the packages that were read. That is not a guarantee: see Coverage for what was not read."); color: Theme.textSecondary; Layout.fillWidth: true }
            ListView {
                id: packageList; objectName: "packageList"
                visible: count > 0; clip: true; reuseItems: false
                Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight * 1.5
                spacing: Theme.spacing12
                ScrollBar.vertical: AppScrollBar {}
                model: page.rows
                delegate: PackageRow { app: page.app; controller: page.scanner; width: packageList.width - Theme.spacing16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AppButton { text: qsTr("Open Findings"); iconName: "shield"; size: "sm"; onClicked: page.app.openPage("FindingsPage") }
            UiText { text: qsTr("Flagged files are quarantined one by one from the Findings page, with a verified recovery copy. Whole packages are not removed from this page: a single package folder is not one of the approved batch-removal sources. Remove the whole node_modules folder from the node_modules page, or run npm uninstall / pip uninstall yourself, and rotate any credentials the package could read."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        }
    }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
