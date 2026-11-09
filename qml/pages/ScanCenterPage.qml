import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    readonly property var scan: app.scanner
    readonly property var runner: app.scanner.jobs
    property var customChecks: ({})
    readonly property var customList: Object.keys(customChecks).filter(id => customChecks[id])
    readonly property bool customNeedsTarget: runner.checks.some(check => check.needsTarget && customChecks[check.id])
    function start(profile) {
        const result = runner.startProfile(profile.id, scan.selectedRoot)
        app.notify(result.message)
    }
    function setCustom(id, value) { const next = Object.assign({}, customChecks); next[id] = value; customChecks = next }
    PageHeader { Layout.fillWidth: true; title: qsTr("Scan center"); description: qsTr("Pick a scan and press Start. Nothing runs on its own, and every check only reads.") }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Target for file scans"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        DrivePicker { Layout.fillWidth: true; drives: page.app.investigation.drives; busy: page.app.investigation.drivesBusy; available: !page.scan.running; onRefresh: page.app.investigation.refreshDrives(); onSelected: path => page.scan.setDriveRoot(path) }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { text: qsTr("Choose folder"); iconName: "folder"; enabled: !page.scan.running; onClicked: page.app.chooseFolder() }
            AppIcon { visible: page.scan.selectedRoot !== ""; name: "folder"; color: Theme.accent }
            UiText { text: page.scan.selectedRoot ? Format.nativePath(page.scan.selectedRoot) : qsTr("No folder or drive chosen. Quick, Deep and Network scans do not need one."); mono: page.scan.selectedRoot !== ""; color: page.scan.selectedRoot ? Theme.textPrimary : Theme.textMuted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            IconButton { visible: page.scan.selectedRoot !== ""; iconName: "x"; label: qsTr("Clear scan target"); enabled: !page.scan.running; onClicked: page.scan.setRootFromUrl("") }
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: page.compact ? Theme.singleColumn : Theme.compactColumns
        columnSpacing: Theme.spacing16; rowSpacing: Theme.spacing16
        Repeater {
            model: page.runner.profiles
            Panel {
                id: card
                required property var modelData
                readonly property bool missingTarget: !!modelData.needsTarget && page.scan.selectedRoot === ""
                Layout.fillWidth: true; Layout.preferredWidth: Theme.statMin; Layout.alignment: Qt.AlignTop
                RowLayout {
                    Layout.fillWidth: true
                    UiText { text: card.modelData.name; font.weight: Theme.semibold; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                    Badge { visible: !card.modelData.builtIn; text: qsTr("Saved"); kind: "info" }
                }
                UiText { visible: text !== ""; text: card.modelData.description; color: Theme.textSecondary; Layout.fillWidth: true }
                UiText { text: card.modelData.checks.map(id => (page.runner.checks.find(check => check.id === id) || {name: id}).name).join(" · "); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                UiText { visible: !!card.modelData.target; text: qsTr("Saved target: %1").arg(Format.nativePath(card.modelData.target)); mono: true; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                RowLayout {
                    Layout.fillWidth: true; spacing: Theme.spacing8
                    AppButton {
                        objectName: card.modelData.id === "filesystem" ? "startInventory" : "start-" + card.modelData.id
                        text: qsTr("Start"); iconName: "play"; variant: "primary"
                        enabled: page.app.storageReady && !card.missingTarget
                        tip: card.missingTarget ? qsTr("Choose a folder or drive first") : page.runner.active ? qsTr("Adds to the queue after the current check") : qsTr("Start now")
                        onClicked: page.start(card.modelData)
                    }
                    UiText { visible: card.missingTarget; text: qsTr("Needs a target"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                    Item { Layout.fillWidth: !card.missingTarget }
                    IconButton { visible: !card.modelData.builtIn; iconName: "trash-2"; label: qsTr("Delete saved profile %1").arg(card.modelData.name); onClicked: page.runner.deleteProfile(card.modelData.id) }
                }
            }
        }
    }
    Panel {
        objectName: "customScan"
        Layout.fillWidth: true
        UiText { text: qsTr("Custom scan"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Choose exactly which checks to run, then start them or save them as a profile."); color: Theme.textSecondary; Layout.fillWidth: true }
        Repeater {
            model: page.runner.checks
            ToggleSwitch {
                required property var modelData
                Layout.fillWidth: true
                text: modelData.needsTarget ? qsTr("%1 — uses the target above").arg(modelData.name) : modelData.name
                checked: !!page.customChecks[modelData.id]
                onToggled: page.setCustom(modelData.id, checked)
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppTextField { id: profileName; label: qsTr("Profile name"); maximumLength: 60; Layout.fillWidth: true }
            AppButton {
                text: qsTr("Save profile"); iconName: "download"; size: "sm"
                enabled: page.app.storageReady && page.customList.length > 0 && profileName.text.trim() !== ""
                onClicked: { const result = page.runner.saveProfile(profileName.text, page.customList, page.customNeedsTarget ? page.scan.selectedRoot : ""); page.app.notify(result.message); if (result.ok) profileName.clear() }
            }
            AppButton {
                objectName: "startCustom"; text: qsTr("Start selected"); iconName: "play"; variant: "primary"; size: "sm"
                enabled: page.app.storageReady && page.customList.length > 0 && (!page.customNeedsTarget || page.scan.selectedRoot !== "")
                onClicked: page.app.notify(page.runner.startChecks(page.customList, page.scan.selectedRoot, profileName.text.trim()).message)
            }
        }
    }
    ScanStatusPanel { Layout.fillWidth: true; app: page.app }
    JobsPanel { Layout.fillWidth: true; app: page.app }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Planned scan types"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Not built yet: duplicate finder, storage usage, cache and log cleanup, node_modules finder, uninstalled-app leftovers and package scanner. They will appear here when they work."); color: Theme.textSecondary; Layout.fillWidth: true }
    }
    UiText { text: qsTr("Scans read only. Removing or quarantining a file always needs your separate confirmation."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
