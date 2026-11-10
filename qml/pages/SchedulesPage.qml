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
    readonly property var store: app.scanner.schedules
    readonly property var scan: app.scanner
    readonly property var dayNames: [qsTr("Mon"), qsTr("Tue"), qsTr("Wed"), qsTr("Thu"), qsTr("Fri"), qsTr("Sat"), qsTr("Sun")]
    readonly property var cadences: ["daily", "weekly", "interval"]
    // Editor state. editId is empty while a new schedule is being written.
    property bool editing: false
    property string editId: ""
    property string profileId: ""
    property string target: ""
    property int cadenceIndex: 0
    property int weekdays: 31
    property int hour: 2
    property int minute: 0
    property int intervalHours: 6
    property bool onlyIdle: false
    property bool onlyAc: false
    property bool skipFullscreen: true
    property bool missedSkip: false
    property string formMessage: ""
    readonly property var selectedProfile: store.profiles.find(profile => profile.id === profileId) || null
    readonly property bool needsTarget: !!selectedProfile && !!selectedProfile.needsTarget

    function profileIndex() { return Math.max(0, store.profiles.findIndex(profile => profile.id === profileId)) }
    function startNew() {
        editId = ""; nameField.text = ""; profileId = store.profiles.length ? store.profiles[0].id : ""
        target = ""; cadenceIndex = 0; weekdays = 31; hour = 2; minute = 0; intervalHours = 6
        onlyIdle = false; onlyAc = false; skipFullscreen = true; missedSkip = false; formMessage = ""; editing = true
    }
    function edit(row) {
        editId = row.id; nameField.text = row.name; profileId = row.profileId; target = row.target
        cadenceIndex = Math.max(0, cadences.indexOf(row.cadence)); weekdays = row.weekdays
        hour = Math.floor(row.minuteOfDay / 60); minute = row.minuteOfDay % 60
        intervalHours = Math.max(1, Math.round(row.intervalMinutes / 60))
        onlyIdle = row.onlyIdle; onlyAc = row.onlyAc; skipFullscreen = row.skipFullscreen; missedSkip = row.missed === "skip"
        formMessage = ""; editing = true
    }
    function save() {
        const result = store.save({
            id: editId, name: nameField.text, profileId: profileId, target: target, cadence: cadences[cadenceIndex],
            weekdays: weekdays, minuteOfDay: hour * 60 + minute, intervalMinutes: intervalHours * 60, enabled: true,
            onlyIdle: onlyIdle, onlyAc: onlyAc, skipFullscreen: skipFullscreen, missed: missedSkip ? "skip" : "run"
        })
        formMessage = result.ok ? "" : result.message
        if (result.ok) { editing = false; app.notify(result.message) }
    }
    function toggleDay(index, on) { weekdays = on ? (weekdays | (1 << index)) : (weekdays & ~(1 << index)) }
    function two(value) { return value < 10 ? "0" + value : String(value) }

    PageHeader {
        Layout.fillWidth: true; title: qsTr("Schedules")
        description: qsTr("Run a read-only scan at set times while ZeroDay Scanner is open, including when it sits in the notification area.")
    }
    Panel {
        objectName: "scheduleRules"
        Layout.fillWidth: true
        UiText { text: qsTr("What schedules can and cannot do"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("They can start a scan profile at the times you choose. Every check in those profiles only reads: a schedule never quarantines, deletes, repairs or changes anything."); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: qsTr("They run only while the app is running. If you quit the app, or the computer is off or asleep, nothing runs; a missed time is handled by the rule you pick. A scan that finds items ends with a notification that shows counts, never file paths."); color: Theme.textSecondary; Layout.fillWidth: true }
        UiText { text: qsTr("Not built yet: running when the app is closed (a Windows Task Scheduler task), monthly or once-only schedules, and a maximum run time."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    }
    Panel {
        objectName: "scheduleList"
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true; spacing: Theme.spacing12
            UiText { text: qsTr("Your schedules"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
            AppButton { objectName: "newSchedule"; text: qsTr("New schedule"); iconName: "clock"; variant: "primary"; size: "sm"; enabled: page.app.storageReady && !page.editing; onClicked: page.startNew() }
        }
        UiText { objectName: "nextRunSummary"; text: page.store.nextRunSummary; color: Theme.textSecondary; Layout.fillWidth: true }
        EmptyState {
            visible: page.store.schedules.length === 0
            Layout.fillWidth: true; iconName: "clock"; title: qsTr("No schedules yet")
            description: page.app.storageReady ? qsTr("Nothing runs on its own. Create a schedule to scan at set times while the app is open.") : qsTr("Local storage is unavailable, so schedules are disabled.")
        }
        Repeater {
            model: page.store.schedules
            Rectangle {
                id: row
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: rowBody.implicitHeight + Theme.spacing24
                radius: Theme.radiusSm; color: Theme.surfaceRaised; border.color: Theme.border
                ColumnLayout {
                    id: rowBody
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing12 }
                    spacing: Theme.spacing8
                    RowLayout {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        UiText { text: row.modelData.name; font.weight: Theme.semibold; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                        Badge { text: row.modelData.running ? qsTr("Running") : row.modelData.enabled ? qsTr("On") : qsTr("Off"); kind: row.modelData.running ? "info" : row.modelData.enabled ? "success" : "warning" }
                    }
                    UiText { text: qsTr("%1 · %2").arg(row.modelData.cadenceText).arg(row.modelData.profileName); Layout.fillWidth: true }
                    UiText { visible: row.modelData.target !== ""; text: Format.nativePath(row.modelData.target); mono: true; font.pixelSize: Theme.caption; color: Theme.textMuted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    UiText { visible: row.modelData.enabled && row.modelData.nextRun !== ""; text: qsTr("Next run: %1").arg(row.modelData.nextRun); color: Theme.textSecondary; Layout.fillWidth: true }
                    UiText { visible: row.modelData.waiting !== ""; text: row.modelData.waiting; color: Theme.warning; Layout.fillWidth: true }
                    UiText {
                        visible: row.modelData.lastResult !== ""
                        text: qsTr("Last result (%1): %2").arg(row.modelData.lastResultTime).arg(row.modelData.lastResult)
                        color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true
                    }
                    UiText { visible: row.modelData.lastResult === "" && row.modelData.enabled; text: qsTr("Has not run yet."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: Theme.spacing8
                        ToggleSwitch { text: qsTr("Enabled"); checked: row.modelData.enabled; onToggled: page.store.setEnabled(row.modelData.id, checked) }
                        AppButton { text: qsTr("Edit"); iconName: "settings"; size: "sm"; enabled: !page.editing; onClicked: page.edit(row.modelData) }
                        AppButton { text: qsTr("Delete"); iconName: "trash-2"; size: "sm"; variant: "danger"; onClicked: deleteConfirm.ask(row.modelData) }
                    }
                }
            }
        }
    }
    Panel {
        objectName: "scheduleEditor"
        visible: page.editing
        Layout.fillWidth: true
        UiText { text: page.editId === "" ? qsTr("New schedule") : qsTr("Edit schedule"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        AppTextField { id: nameField; objectName: "scheduleName"; label: qsTr("Schedule name"); maximumLength: 60; Layout.fillWidth: true }
        UiText { text: qsTr("Scan profile (every profile only reads)"); color: Theme.textSecondary; Layout.fillWidth: true }
        AppComboBox {
            id: profileBox; objectName: "scheduleProfile"; label: qsTr("Scan profile"); Layout.fillWidth: true
            model: page.store.profiles; textRole: "name"
            currentIndex: page.profileIndex()
            onActivated: index => page.profileId = page.store.profiles[index].id
        }
        UiText { visible: page.selectedProfile !== null; text: page.selectedProfile ? page.selectedProfile.description : ""; color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        ColumnLayout {
            visible: page.needsTarget || page.target !== ""
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText { text: page.needsTarget ? qsTr("Folder or drive to scan (required)") : qsTr("Folder or drive to scan"); color: Theme.textSecondary; Layout.fillWidth: true }
            UiText { text: page.target !== "" ? Format.nativePath(page.target) : qsTr("None chosen"); mono: page.target !== ""; color: page.target !== "" ? Theme.textPrimary : Theme.textMuted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            Flow {
                Layout.fillWidth: true; spacing: Theme.spacing8
                AppButton { text: qsTr("Use the Scan center target"); iconName: "folder"; size: "sm"; enabled: page.scan.selectedRoot !== ""; tip: qsTr("Choose a folder or drive in the Scan center first"); onClicked: page.target = page.scan.selectedRoot }
                AppButton { visible: page.target !== ""; text: qsTr("Clear"); iconName: "x"; size: "sm"; onClicked: page.target = "" }
            }
        }
        UiText { text: qsTr("When"); color: Theme.textSecondary; Layout.fillWidth: true }
        SegmentedControl { objectName: "scheduleCadence"; options: [qsTr("Daily"), qsTr("Weekly"), qsTr("Every few hours")]; currentIndex: page.cadenceIndex; onActivated: index => page.cadenceIndex = index }
        Flow {
            visible: page.cadenceIndex === 1
            Layout.fillWidth: true; spacing: Theme.spacing8
            Repeater {
                model: 7
                AppButton {
                    required property int index
                    text: page.dayNames[index]; size: "sm"; checkable: true
                    checked: ((page.weekdays >> index) & 1) === 1
                    variant: checked ? "primary" : "secondary"
                    Accessible.name: qsTr("%1: %2").arg(text).arg(checked ? qsTr("selected") : qsTr("not selected"))
                    onClicked: page.toggleDay(index, checked)
                }
            }
        }
        Flow {
            visible: page.cadenceIndex !== 2
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText { text: qsTr("At"); color: Theme.textSecondary; verticalAlignment: Text.AlignVCenter; height: hourBox.height }
            SpinBox { id: hourBox; objectName: "scheduleHour"; from: 0; to: 23; value: page.hour; editable: true; Accessible.name: qsTr("Hour"); textFromValue: value => page.two(value); onValueModified: page.hour = value }
            UiText { text: ":"; verticalAlignment: Text.AlignVCenter; height: hourBox.height }
            SpinBox { id: minuteBox; objectName: "scheduleMinute"; from: 0; to: 59; value: page.minute; editable: true; Accessible.name: qsTr("Minute"); textFromValue: value => page.two(value); onValueModified: page.minute = value }
            UiText { text: qsTr("(computer's local time)"); color: Theme.textMuted; font.pixelSize: Theme.caption; verticalAlignment: Text.AlignVCenter; height: hourBox.height }
        }
        Flow {
            visible: page.cadenceIndex === 2
            Layout.fillWidth: true; spacing: Theme.spacing8
            UiText { text: qsTr("Every"); color: Theme.textSecondary; verticalAlignment: Text.AlignVCenter; height: intervalBox.height }
            SpinBox { id: intervalBox; objectName: "scheduleInterval"; from: 1; to: 168; value: page.intervalHours; editable: true; Accessible.name: qsTr("Hours between scans"); onValueModified: page.intervalHours = value }
            UiText { text: qsTr("hours, counted from the previous run"); color: Theme.textSecondary; verticalAlignment: Text.AlignVCenter; height: intervalBox.height }
        }
        UiText { text: qsTr("Only run when"); color: Theme.textSecondary; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("the computer is idle (no keyboard or mouse for 5 minutes)"); checked: page.onlyIdle; onToggled: page.onlyIdle = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("it is plugged in (on AC power)"); checked: page.onlyAc; onToggled: page.onlyAc = checked; Layout.fillWidth: true }
        ToggleSwitch { text: qsTr("no full-screen app or presentation is active"); checked: page.skipFullscreen; onToggled: page.skipFullscreen = checked; Layout.fillWidth: true }
        UiText { text: qsTr("If a condition cannot be read, the run waits instead of assuming it is fine. A run that waits more than 2 hours counts as missed."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
        UiText { text: qsTr("If a run is missed (the app was closed or the computer was off)"); color: Theme.textSecondary; Layout.fillWidth: true }
        SegmentedControl { objectName: "scheduleMissed"; options: [qsTr("Run when possible"), qsTr("Skip it")]; currentIndex: page.missedSkip ? 1 : 0; onActivated: index => page.missedSkip = index === 1 }
        InlineBanner { visible: page.formMessage !== ""; Layout.fillWidth: true; kind: "warning"; text: page.formMessage }
        Flow {
            Layout.fillWidth: true; spacing: Theme.spacing8
            AppButton { objectName: "saveSchedule"; text: qsTr("Save schedule"); iconName: "circle-check"; variant: "primary"; enabled: page.app.storageReady && nameField.text.trim() !== "" && page.profileId !== ""; onClicked: page.save() }
            AppButton { text: qsTr("Cancel"); onClicked: page.editing = false }
        }
    }
    ConfirmDialog {
        id: deleteConfirm
        objectName: "deleteScheduleDialog"
        property var entry: ({})
        function ask(row) { entry = row; open() }
        title: qsTr("Delete schedule?")
        message: qsTr("The schedule is removed. Scans it already ran, and their findings, are kept.")
        confirmText: qsTr("Delete schedule")
        UiText { text: deleteConfirm.entry.name || ""; font.weight: Theme.semibold; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
        onConfirmed: page.store.remove(entry.id)
    }
    UiText { text: qsTr("Scheduled scans use the same read-only checks as the Scan center. Start with Windows is in Settings."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
