import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// Results of a storage measurement: totals, accuracy notes and the four views.
ColumnLayout {
    id: root
    required property var app
    readonly property var storage: app.scanner.storage
    readonly property var summary: storage.summary
    readonly property bool compact: width < Theme.compact
    property int view: 0
    spacing: Theme.spacing24
    function percent(share) { return (Number(share || 0) * 100).toFixed(1) + "%" }
    function showFiles(group) { storage.fileGroup = group; view = 0 }
    function reveal(path) { if (!storage.reveal(path)) app.notify(storage.status) }
    GridLayout {
        Layout.fillWidth: true
        columns: root.compact ? Theme.compactColumns : Theme.wideColumns + 1
        columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Files"); iconName: "files"; value: Format.count(root.summary.files); subtext: qsTr("As of %1").arg(root.storage.asOf) }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Size"); iconName: "hard-drive"; value: Format.bytes(root.summary.logical); subtext: qsTr("Total of file sizes") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Size on disk"); iconName: "hard-drive"; value: Format.bytes(root.summary.onDisk); subtext: qsTr("Space actually used") }
        StatCard { Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; label: qsTr("Folders"); iconName: "folder"; value: Format.count(root.summary.folders); subtext: qsTr("Below the selected location") }
    }
    InlineBanner {
        visible: !root.summary.complete
        Layout.fillWidth: true; kind: "warning"
        text: root.summary.cancelled ? qsTr("Measurement stopped early. Totals cover only what was measured.")
            : qsTr("Folders that could not be read: %1. They are not counted, so totals are incomplete.").arg(Format.count(root.summary.unreadable))
    }
    InlineBanner {
        objectName: "storageProtected"
        visible: Number(root.summary.protectedFolders || 0) + Number(root.summary.protectedFiles || 0) > 0
        Layout.fillWidth: true; kind: "info"
        text: qsTr("Not scanned: %1 protected folders (Windows, installed programs and system data) and %2 Windows files using %3 (page, hibernation and swap files). They are left out on purpose so they can't be removed by mistake, and are not included in these totals. The Windows files' sizes are changed in Windows settings; see the list below.")
            .arg(Format.count(root.summary.protectedFolders)).arg(Format.count(root.summary.protectedFiles)).arg(Format.bytes(root.summary.protectedFileBytes))
    }
    UiText {
        Layout.fillWidth: true; color: Theme.textSecondary; font.pixelSize: Theme.caption
        text: qsTr("Hard-linked files are counted once (%1 extra names skipped). Cloud files not stored on this PC: %2 (%3, not downloaded). Junctions and links not followed: %4.")
            .arg(Format.count(root.summary.hardLinkDuplicates)).arg(Format.count(root.summary.placeholders))
            .arg(Format.bytes(root.summary.placeholderBytes)).arg(Format.count(root.summary.linksSkipped))
    }
    SegmentedControl {
        objectName: "storageViews"
        currentIndex: root.view
        options: [qsTr("Largest files"), qsTr("Folders"), qsTr("By type"), qsTr("By size")]
        onActivated: index => root.view = index
    }
    Panel {
        visible: root.view === 0
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true
            UiText { text: qsTr("Largest files · %1").arg(root.storage.fileGroupLabel); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            AppButton { visible: root.storage.fileGroup !== ""; text: qsTr("Show all types"); size: "sm"; onClicked: root.storage.fileGroup = "" }
        }
        GridLayout {
            Layout.fillWidth: true; columns: root.compact ? 1 : 4
            columnSpacing: Theme.spacing8; rowSpacing: Theme.spacing8
            SearchField { objectName: "storageSearch"; label: qsTr("Filter by path"); Layout.fillWidth: true; Layout.columnSpan: root.compact ? 1 : 4; onTextChanged: root.storage.query = text }
            AppComboBox {
                objectName: "storageSort"
                readonly property var keys: ["size", "oldest", "newest", "name"]
                Layout.fillWidth: true; label: qsTr("Largest first")
                model: [qsTr("Largest first"), qsTr("Oldest first"), qsTr("Newest first"), qsTr("Name A to Z")]
                onActivated: index => root.storage.sortBy = keys[index]
            }
            AppComboBox {
                objectName: "storageMinimum"
                readonly property var sizes: [0, 10 * 1048576, 100 * 1048576, 1073741824]
                Layout.fillWidth: true; label: qsTr("Any size")
                model: [qsTr("Any size"), qsTr("10 MB or larger"), qsTr("100 MB or larger"), qsTr("1 GB or larger")]
                onActivated: index => root.storage.minimumBytes = sizes[index]
            }
            AppComboBox {
                readonly property var days: [0, 30, 90, 180, 365]
                Layout.fillWidth: true; label: qsTr("Any age")
                model: [qsTr("Any age"), qsTr("Not changed in 30 days"), qsTr("Not changed in 90 days"), qsTr("Not changed in 180 days"), qsTr("Not changed in a year")]
                onActivated: index => root.storage.olderThanDays = days[index]
                Layout.columnSpan: root.compact ? 1 : 2
            }
        }
        UiText { visible: root.storage.files.length === 0; text: qsTr("No files match these filters."); color: Theme.textSecondary; Layout.fillWidth: true }
        ListView {
            id: fileList; objectName: "storageFiles"
            Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight
            visible: count > 0; clip: true; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            model: root.storage.files
            delegate: StorageRow {
                required property var modelData
                width: fileList.width - Theme.spacing16
                title: modelData.name
                path: modelData.path
                sizeText: Format.bytes(modelData.logical)
                share: modelData.share
                detail: [modelData.category, qsTr("%1 on disk").arg(Format.bytes(modelData.onDisk)), modelData.modified,
                         modelData.placeholder ? qsTr("cloud file, not on this PC") : "", root.percent(modelData.share)].filter(part => !!part).join(" · ")
                onReveal: root.reveal(modelData.path)
                onCopy: root.app.scanner.ui.copyText(modelData.path)
                pickable: true
                picked: { root.storage.pickRevision; return root.storage.isPicked(modelData.path) }
                pickBlocked: modelData.pickBlocked || ""
                onPickToggled: picked => { const refusal = root.storage.setPicked(modelData.path, picked); if (refusal) root.app.notify(refusal) }
            }
        }
    }
    Panel {
        visible: root.view === 1
        Layout.fillWidth: true
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing4
            AppButton { text: qsTr("Up"); iconName: "arrow-up"; size: "sm"; enabled: root.storage.breadcrumb.length > 1; onClicked: root.storage.openParent() }
            Repeater {
                model: root.storage.breadcrumb
                AppButton { required property var modelData; text: Format.nativePath(modelData.name); size: "sm"; variant: "ghost"; onClicked: root.storage.openFolder(modelData.index) }
            }
        }
        UiText { visible: root.storage.folders.length === 0; text: qsTr("No sub-folders here."); color: Theme.textSecondary; Layout.fillWidth: true }
        ListView {
            id: folderList; objectName: "storageFolders"
            Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight
            visible: count > 0; clip: true; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            model: root.storage.folders
            delegate: StorageRow {
                required property var modelData
                width: folderList.width - Theme.spacing16
                title: modelData.name; path: modelData.path; openable: true
                sizeText: Format.bytes(modelData.logical); share: modelData.share
                detail: qsTr("%1 files · %2 on disk · %3").arg(Format.count(modelData.files)).arg(Format.bytes(modelData.onDisk)).arg(root.percent(modelData.share))
                onOpen: root.storage.openFolder(modelData.index)
                onReveal: root.reveal(modelData.path)
                onCopy: root.app.scanner.ui.copyText(modelData.path)
            }
        }
        UiText { text: qsTr("Largest folders anywhere"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        ListView {
            id: largestList
            Layout.fillWidth: true; Layout.preferredHeight: Theme.shortTableHeight
            visible: count > 0; clip: true; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            model: root.storage.largestFolders
            delegate: StorageRow {
                required property var modelData
                width: largestList.width - Theme.spacing16
                title: modelData.name; path: modelData.path; openable: true
                sizeText: Format.bytes(modelData.logical); share: modelData.share
                detail: qsTr("%1 files · %2").arg(Format.count(modelData.files)).arg(root.percent(modelData.share))
                onOpen: root.storage.openFolder(modelData.index)
                onReveal: root.reveal(modelData.path)
                onCopy: root.app.scanner.ui.copyText(modelData.path)
            }
        }
    }
    Panel {
        visible: root.view === 2
        Layout.fillWidth: true
        UiText { text: qsTr("By type"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Types come from file extensions and folders. Caches and temporary files are files inside cache or temp folders and temporary extensions (.tmp, .dmp, partial downloads); programs there keep their own type. Windows and installed programs are not scanned."); color: Theme.textSecondary; Layout.fillWidth: true }
        Repeater {
            model: root.storage.categories
            StorageGroupRow {
                required property var modelData
                Layout.fillWidth: true
                label: modelData.label; share: modelData.share
                detail: qsTr("%1 files · %2 · %3 on disk · %4").arg(Format.count(modelData.files)).arg(Format.bytes(modelData.logical)).arg(Format.bytes(modelData.onDisk)).arg(root.percent(modelData.share))
                enabled: Number(modelData.files) > 0
                onActivated: root.showFiles("category:" + modelData.key)
            }
        }
    }
    Panel {
        visible: root.view === 3
        Layout.fillWidth: true
        UiText { text: qsTr("By size"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        Repeater {
            model: root.storage.buckets
            StorageGroupRow {
                required property var modelData
                Layout.fillWidth: true
                label: modelData.label; share: modelData.share
                detail: qsTr("%1 files · %2 · %3").arg(Format.count(modelData.files)).arg(Format.bytes(modelData.logical)).arg(root.percent(modelData.share))
                enabled: Number(modelData.files) > 0
                onActivated: root.showFiles("bucket:" + modelData.index)
            }
        }
        UiText { text: qsTr("Folders with the most small files"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true; topPadding: Theme.spacing8 }
        Repeater {
            model: root.storage.smallFileFolders
            StorageRow {
                required property var modelData
                Layout.fillWidth: true
                title: modelData.name; path: modelData.path; openable: true
                sizeText: qsTr("%1 small files").arg(Format.count(modelData.smallFiles))
                share: modelData.share
                onOpen: { root.storage.openFolder(modelData.index); root.view = 1 }
                onReveal: root.reveal(modelData.path)
                onCopy: root.app.scanner.ui.copyText(modelData.path)
            }
        }
    }
    Panel {
        objectName: "storageEmptyFolders"
        visible: root.view === 3 && root.storage.emptyFolders.length > 0
        Layout.fillWidth: true
        UiText { text: qsTr("Empty folders"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            text: qsTr("Folders with no files anywhere inside them (%1 shown). Listed only; nothing is removed here. Some apps create empty folders on purpose, so check before you delete one in File Explorer.").arg(Format.count(root.storage.emptyFolders.length))
            color: Theme.textSecondary; Layout.fillWidth: true
        }
        Repeater {
            model: root.storage.emptyFolders
            StorageRow {
                required property var modelData
                Layout.fillWidth: true
                title: modelData.name; path: modelData.path; sizeText: qsTr("Empty"); share: 0
                onReveal: root.reveal(modelData.path)
                onCopy: root.app.scanner.ui.copyText(modelData.path)
            }
        }
    }
    Panel {
        objectName: "storageSkipped"
        visible: root.storage.skipped.length > 0
        Layout.fillWidth: true
        UiText { text: qsTr("Not scanned (protected)"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Windows, installed programs and system data are never measured or listed, so nothing in them can be picked for removal. Uninstall programs from Windows Settings instead."); color: Theme.textSecondary; Layout.fillWidth: true }
        Repeater {
            model: root.storage.skipped
            UiText {
                required property var modelData
                text: Format.nativePath(modelData.path) + (Number(modelData.bytes || 0) > 0 ? " · " + Format.bytes(modelData.bytes) : "") + " · " + modelData.reason
                mono: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true
            }
        }
    }
    Panel {
        visible: root.storage.problems.length > 0
        Layout.fillWidth: true
        UiText { text: qsTr("Not counted"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        Repeater {
            model: root.storage.problems
            UiText { required property var modelData; text: Format.nativePath(modelData.path) + ": " + modelData.reason; mono: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
        }
    }
}
