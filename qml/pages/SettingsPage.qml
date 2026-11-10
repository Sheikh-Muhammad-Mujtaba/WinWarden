import QtQuick
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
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
        ToggleSwitch { objectName: "compactDensity"; text: qsTr("Compact density"); checked: page.app.scanner.ui.compactDensity; onToggled: page.app.scanner.ui.compactDensity = checked; Layout.fillWidth: true }
        UiText { text: qsTr("Compact density tightens row heights, card padding and gaps so more fits on screen. Comfortable is the default."); color: Theme.textSecondary; Layout.fillWidth: true }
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
        UiText { text: Format.nativePath(page.app.storagePath); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: qsTr("SQLite stores sensitive paths and findings locally; it is not encrypted. Quarantine objects use Windows user-bound encryption. Manage retained scan records in History."); color: Theme.textSecondary; Layout.fillWidth: true }
        AppButton { text: qsTr("Manage history"); iconName: "clock"; onClicked: page.app.openPage("HistoryPage") }
    }
    Panel {
        objectName: "aboutPanel"
        Layout.fillWidth: true
        UiText { text: qsTr("About this workspace"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("ZeroDay Scanner 0.2.0-preview · local workspace"); font.weight: Theme.semibold; Layout.fillWidth: true }
        UiText { text: qsTr("There is no cloud account, sign-in or upload. Everything stays on this device."); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: qsTr("Windows account: %1").arg(page.app.scanner.elevation.account || qsTr("unknown")); color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        AppButton { text: qsTr("Copy database path"); iconName: "copy"; onClicked: page.app.scanner.ui.copyText(Format.nativePath(page.app.storagePath)) }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Detection and visibility"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: page.app.investigation.indicatorInfo; color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: page.app.investigation.patternsAvailable ? qsTr("Optional YARA-X pattern engine is available.") : qsTr("Optional YARA-X pattern engine is unavailable in this build."); Layout.fillWidth: true }
        UiText { text: qsTr("No automatic uploads, active port scanning or request capture. Indicator matches are evidence for review, not proof of execution."); color: Theme.textMuted; Layout.fillWidth: true }
    }
    Panel {
        id: noticePanel; objectName: "notificationSettings"
        Layout.fillWidth: true
        readonly property var center: page.app.scanner.notifications
        readonly property var prefs: center.preferences
        readonly property var kinds: [
            {id: "known_malicious", name: qsTr("Published indicator matches")},
            {id: "findings", name: qsTr("Items that need review")},
            {id: "scan_finished", name: qsTr("Finished scans")},
            {id: "check_failed", name: qsTr("Checks that could not finish")},
            {id: "action_finished", name: qsTr("Quarantine and delete results")}
        ]
        readonly property var hours: Array.from({length: 24}, (_, hour) => ("0" + hour).slice(-2) + ":00")
        UiText { text: qsTr("Notifications"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Every event is kept under the bell. Choose which ones also show a Windows pop-up. Pop-ups show counts, never file paths."); color: Theme.textSecondary; Layout.fillWidth: true }
        Repeater {
            model: noticePanel.kinds
            ToggleSwitch {
                required property var modelData
                Layout.fillWidth: true
                text: qsTr("Pop-up: %1").arg(modelData.name)
                checked: !!noticePanel.prefs.popups && noticePanel.prefs.popups[modelData.id] !== false
                onToggled: noticePanel.center.setPopupEnabled(modelData.id, checked)
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: qsTr("Only pop up for"); Layout.fillWidth: true }
            AppComboBox {
                label: qsTr("Minimum pop-up severity"); Layout.preferredWidth: Theme.statMin
                model: [qsTr("Everything"), qsTr("Warnings and above"), qsTr("Indicator matches only")]
                currentIndex: Math.max(0, ["info", "warning", "high"].indexOf(noticePanel.prefs.minimum))
                onActivated: noticePanel.center.setMinimumSeverity(["info", "warning", "high"][currentIndex])
            }
        }
        ToggleSwitch {
            id: quiet; text: qsTr("Quiet hours (no pop-ups)"); Layout.fillWidth: true
            checked: !!noticePanel.prefs.quietHours
            onToggled: noticePanel.center.setQuietHours(checked, quietStart.currentIndex, quietEnd.currentIndex)
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12; visible: quiet.checked
            UiText { text: qsTr("From"); }
            AppComboBox { id: quietStart; label: qsTr("Quiet hours start"); model: noticePanel.hours; currentIndex: noticePanel.prefs.quietStartHour || 0; Layout.preferredWidth: Theme.statMin / 2; onActivated: noticePanel.center.setQuietHours(true, currentIndex, quietEnd.currentIndex) }
            UiText { text: qsTr("to") }
            AppComboBox { id: quietEnd; label: qsTr("Quiet hours end"); model: noticePanel.hours; currentIndex: noticePanel.prefs.quietEndHour || 0; Layout.preferredWidth: Theme.statMin / 2; onActivated: noticePanel.center.setQuietHours(true, quietStart.currentIndex, currentIndex) }
            Item { Layout.fillWidth: true }
        }
        ToggleSwitch {
            objectName: "closeToTray"; Layout.fillWidth: true
            enabled: noticePanel.center.trayAvailable
            text: noticePanel.center.trayAvailable ? qsTr("Keep running in the notification area when the window is closed") : qsTr("Keep running when closed (notification area unavailable)")
            checked: noticePanel.center.closeToTray
            onToggled: noticePanel.center.closeToTray = checked
        }
        UiText { text: qsTr("Starting with Windows arrives with scheduled scans (planned)."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    Panel {
        id: performancePanel; objectName: "performanceSettings"
        Layout.fillWidth: true
        readonly property var ui: page.app.scanner.ui
        readonly property var system: ui.system
        Component.onCompleted: ui.refreshSystem(page.app.scanner.selectedRoot || "C:/")
        UiText { text: qsTr("Performance"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText {
            Layout.fillWidth: true; color: Theme.textSecondary
            visible: performancePanel.system.physicalCores !== undefined
            text: qsTr("%1 cores (%2 threads) · %3 free of %4 memory · %5 disk%6").arg(performancePanel.system.physicalCores).arg(performancePanel.system.logicalCores)
                .arg(Format.bytes(performancePanel.system.freeRam)).arg(Format.bytes(performancePanel.system.totalRam)).arg(performancePanel.system.disk)
                .arg(performancePanel.system.onBattery ? qsTr(" · on battery") : "")
        }
        UiText {
            Layout.fillWidth: true
            visible: performancePanel.system.hashWorkers !== undefined
            text: qsTr("Automatic plan: %1 file reader(s). %2.").arg(performancePanel.system.hashWorkers).arg(performancePanel.system.reason)
        }
        UiText {
            Layout.fillWidth: true; color: Theme.textMuted; font.pixelSize: Theme.caption
            text: qsTr("Graphics: %1. The interface draws on the graphics card; scanning stays on the processor because it is limited by disk speed.")
                .arg((performancePanel.system.gpus || []).filter(gpu => !gpu.software).map(gpu => gpu.name).join(", ") || qsTr("none detected"))
        }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: qsTr("Maximum file readers"); Layout.fillWidth: true }
            AppComboBox {
                objectName: "maxReaders"; label: qsTr("Maximum file readers"); Layout.preferredWidth: Theme.statMin
                model: [qsTr("Automatic"), "1", "2", "4", "8", "16"]
                currentIndex: Math.max(0, [0, 1, 2, 4, 8, 16].indexOf(performancePanel.ui.maxHashWorkers))
                onActivated: { performancePanel.ui.maxHashWorkers = [0, 1, 2, 4, 8, 16][currentIndex]; performancePanel.ui.refreshSystem(page.app.scanner.selectedRoot || "C:/") }
            }
        }
        ToggleSwitch { text: qsTr("Reuse hashes of unchanged files"); checked: performancePanel.ui.reuseHashes; onToggled: performancePanel.ui.reuseHashes = checked; Layout.fillWidth: true }
        UiText {
            Layout.fillWidth: true; color: Theme.textMuted; font.pixelSize: Theme.caption
            text: qsTr("Repeat scans skip re-reading a file whose ID, size and modified/created times are unchanged. A program that changes a file and then restores those times would not be re-read; Deep scans always re-read every file.")
        }
        UiText {
            visible: performancePanel.ui.uiStalls > 0; Layout.fillWidth: true; color: Theme.warning; font.pixelSize: Theme.caption
            text: qsTr("The window was unresponsive %1 time(s) this session (longest %2 ms).").arg(performancePanel.ui.uiStalls).arg(performancePanel.ui.longestStallMs)
        }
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
        id: startupPanel; objectName: "startupSettings"
        Layout.fillWidth: true
        readonly property var startup: page.app.scanner.startup
        UiText { text: qsTr("Start with Windows"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Off by default. When on, ZeroDay Scanner starts minimized in the notification area each time you sign in, so your schedules can run. It starts in limited mode without asking for administrator rights. Nothing scans until a schedule or you start it."); color: Theme.textSecondary; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            Badge { text: startupPanel.startup.enabled ? qsTr("On") : qsTr("Off"); kind: startupPanel.startup.enabled ? "success" : "info" }
            UiText { visible: !startupPanel.startup.available; text: qsTr("Not available on this platform."); color: Theme.textMuted; Layout.fillWidth: true }
            Item { Layout.fillWidth: true }
        }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { objectName: "startupTurnOn"; visible: !startupPanel.startup.enabled; text: qsTr("Turn on..."); iconName: "play"; enabled: startupPanel.startup.available; onClicked: startupConfirm.open() }
            AppButton { objectName: "startupTurnOff"; visible: startupPanel.startup.enabled; text: qsTr("Turn off and remove the entry"); iconName: "x"; onClicked: page.app.notify(startupPanel.startup.disable().message) }
        }
        InlineBanner { visible: startupPanel.startup.status !== ""; Layout.fillWidth: true; kind: "warning"; text: startupPanel.startup.status }
        UiText { visible: startupPanel.startup.enabled; text: startupPanel.startup.command; mono: true; font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        UiText { text: qsTr("This adds one entry under your account's Windows startup list (HKCU Run). The setup program's uninstaller removes it. A task that starts the app with administrator rights was not used, because it would skip the UAC prompt."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    ConfirmDialog {
        id: startupConfirm
        objectName: "startupConfirmDialog"
        title: qsTr("Start ZeroDay Scanner with Windows?")
        message: qsTr("This adds a startup entry for your Windows account. The app will open minimized in the notification area at sign-in, in limited mode, and only run scans you scheduled. You can remove the entry here at any time.")
        confirmText: qsTr("Add startup entry"); variant: "primary"
        UiText { text: startupPanel.startup.command; mono: true; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        onConfirmed: page.app.notify(startupPanel.startup.enable(true).message)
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
    UiText { text: qsTr("ZeroDay Scanner 0.2.0-preview · Windows desktop · Ctrl+K opens commands."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
