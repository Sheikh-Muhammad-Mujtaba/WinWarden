import QtQuick
import QtQuick.Layouts
import ".."
import "../components"
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    PageHeader { title: qsTr("Settings"); description: qsTr("Preferences apply immediately and stay on this device."); Layout.fillWidth: true }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Appearance"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Dark appearance"); checked: page.app.scanner.darkTheme; onToggled: page.app.scanner.darkTheme = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Reduce motion"); checked: page.app.scanner.ui.reducedMotion; onToggled: page.app.scanner.ui.reducedMotion = checked; Layout.fillWidth: true }
        UiText { text: qsTr("Reduced motion removes transitions and animated loading indicators."); color: Theme.textSecondary; Layout.fillWidth: true }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Scan preferences"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("Start inventories paused"); checked: page.app.scanner.ui.startPaused; onToggled: page.app.scanner.ui.startPaused = checked; Layout.fillWidth: true }
        UiText { text: qsTr("Review the target before resuming collection. Pause and cancellation are checked between directory entries and file-read chunks."); color: Theme.textSecondary; Layout.fillWidth: true }
        InlineBanner { Layout.fillWidth: true; text: qsTr("Read-only collection, complete SHA-256 hashing and file-action confirmations are always enabled.") }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Local workspace"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: page.app.storageMessage; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: page.app.storagePath; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: qsTr("SQLite stores sensitive paths and findings locally; it is not encrypted. Quarantine objects use Windows user-bound encryption. Manage retained scan records in History."); color: Theme.textSecondary; Layout.fillWidth: true }
        AppButton { text: qsTr("Manage history"); iconName: "clock"; onClicked: page.app.openPage("HistoryPage") }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Detection and visibility"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: page.app.investigation.indicatorInfo; color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: page.app.investigation.patternsAvailable ? qsTr("Optional YARA-X pattern engine is available.") : qsTr("Optional YARA-X pattern engine is unavailable in this build."); Layout.fillWidth: true }
        UiText { text: qsTr("No automatic uploads, active port scanning or request capture. Indicator matches are evidence for review, not proof of execution."); color: Theme.textMuted; Layout.fillWidth: true }
    }
    Panel {
        id: adminPanel; objectName: "administratorSettings"
        Layout.fillWidth: true
        readonly property var elevation: page.app.scanner.elevation
        UiText { text: qsTr("Administrator rights"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            Layout.fillWidth: true; color: Theme.textSecondary
            text: adminPanel.elevation.elevated ? qsTr("Running as administrator (%1). Whole-drive scans, Windows log folders and repair tools are available.").arg(adminPanel.elevation.account)
                : qsTr("Limited mode (%1). Some folders and the Windows repair tools need administrator rights.").arg(adminPanel.elevation.account)
        }
        ToggleSwitch { text: qsTr("Ask for administrator rights when the app opens"); checked: adminPanel.elevation.promptAtLaunch; onToggled: adminPanel.elevation.promptAtLaunch = checked; Layout.fillWidth: true }
        AppButton { visible: !adminPanel.elevation.elevated; text: qsTr("Restart as administrator"); iconName: "lock"; onClicked: adminPanel.elevation.restartElevated() }
        InlineBanner { visible: adminPanel.elevation.status !== ""; Layout.fillWidth: true; kind: "warning"; text: adminPanel.elevation.status }
        InlineBanner {
            visible: adminPanel.elevation.elevated && !adminPanel.elevation.protectedFolder; Layout.fillWidth: true; kind: "warning"
            text: qsTr("This copy runs as administrator from a folder your account can change. Install it with the setup program (Program Files) so other programs cannot alter it.")
        }
        UiText { text: qsTr("Administrator rights never skip confirmations or protected-location checks, and scans stay read-only."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    Panel {
        objectName: "trustedFiles"
        Layout.fillWidth: true
        UiText { text: qsTr("Trusted files"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Contents you marked safe. Scans still record them but list them as Trusted instead of needing review. A published indicator match always returns to review."); color: Theme.textSecondary; Layout.fillWidth: true }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { text: qsTr("Export list"); iconName: "download"; size: "sm"; enabled: page.app.investigation.trustedContent.length > 0; onClicked: page.app.exportTrust() }
            AppButton { text: qsTr("Import list"); iconName: "upload"; size: "sm"; enabled: !page.app.busy; onClicked: page.app.importTrust() }
        }
        UiText { visible: page.app.investigation.trustedContent.length === 0; text: qsTr("No trusted files yet. Use Mark as safe on a finding."); color: Theme.textMuted; Layout.fillWidth: true }
        Repeater {
            model: page.app.investigation.trustedContent
            RowLayout {
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing12
                ColumnLayout {
                    Layout.fillWidth: true; spacing: Theme.spacing4
                    UiText { text: modelData.examplePath || qsTr("Imported hash"); mono: true; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                    UiText { text: modelData.sha256; mono: true; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                    UiText { text: [modelData.createdUtc, modelData.note].filter(Boolean).join(" · "); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                }
                AppButton { text: qsTr("Revoke"); iconName: "rotate-ccw"; size: "sm"; enabled: !page.app.busy; onClicked: page.app.revokeTrust(modelData.sha256) }
            }
        }
    }
    AppButton { text: qsTr("Reset preferences"); iconName: "rotate-ccw"; onClicked: page.app.resetPreferences() }
    UiText { text: qsTr("ZeroDay Scanner 0.1.0-dev · Windows desktop · Ctrl+K opens commands."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
