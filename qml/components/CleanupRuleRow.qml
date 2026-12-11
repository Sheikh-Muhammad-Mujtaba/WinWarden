import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One catalog rule in the Storage & caches view. The checkbox asks the C++ model;
// a refused change (report-only, skipped or empty rule) snaps back.
Column {
    id: root
    required property var app
    required property var rulesModel
    required property int index
    required property string ruleId
    required property string tier
    required property string ruleState
    required property string reason
    required property var files
    required property var bytes
    required property string oldest
    required property string newest
    required property var recentFiles
    required property var recentBytes
    required property var protectedFiles
    required property var placeholders
    required property var linksSkipped
    required property string roots
    required property string processes
    required property bool verified
    required property string provenance
    required property string guidance
    required property bool selected
    required property bool selectable
    required property string appName
    readonly property bool guidanceOnly: ruleState === "guidance_only"
    readonly property var stateLabels: ({
        measured: qsTr("Measured"), partial: qsTr("Partly measured"), not_found: qsTr("Not present"),
        skipped_running: qsTr("Skipped: app running"), needs_admin: qsTr("Needs administrator"), unreadable: qsTr("Could not be read"),
        guidance_only: qsTr("Guidance only"), unavailable: qsTr("Unavailable"), cancelled: qsTr("Not measured")
    })
    readonly property var tierLabels: ({ cache: qsTr("Cache"), regenerable: qsTr("Re-downloaded"), history: qsTr("History"), report_only: qsTr("Report only") })
    readonly property string stateKind: ruleState === "measured" ? "success" : ruleState === "not_found" || ruleState === "guidance_only" ? "info" : "warning"
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        AppCheckBox {
            objectName: "selectRule"
            visible: !root.guidanceOnly && root.tier !== "report_only"
            enabled: root.selectable || root.selected
            text: qsTr("Include")
            checked: root.selected
            Accessible.name: qsTr("Select %1").arg(root.appName)
            onToggled: {
                const refusal = root.rulesModel.setSelected(root.index, checked)
                if (refusal) {
                    checked = Qt.binding(() => root.selected)
                    root.app.notify(refusal)
                }
            }
        }
        UiText { text: root.appName; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { visible: !root.guidanceOnly; text: Format.bytes(root.bytes); font.weight: Theme.medium }
    }
    Flow {
        width: parent.width; spacing: Theme.spacing8
        Badge { text: root.tierLabels[root.tier] || root.tier; kind: root.tier === "report_only" ? "warning" : "info"; iconName: "info" }
        Badge { text: root.stateLabels[root.ruleState] || root.ruleState; kind: root.stateKind }
        Badge { visible: !root.verified; text: qsTr("Folder names not verified on a real PC"); kind: "info"; iconName: "circle-alert" }
    }
    UiText {
        visible: !root.guidanceOnly && root.ruleState !== "not_found"
        text: qsTr("%1 files · oldest %2 · newest %3").arg(Format.count(root.files)).arg(root.oldest || qsTr("unknown")).arg(root.newest || qsTr("unknown"))
        color: Theme.textSecondary; font.pixelSize: Theme.caption; width: parent.width
    }
    UiText {
        visible: root.recentFiles > 0 || root.protectedFiles > 0 || root.linksSkipped > 0 || root.placeholders > 0
        text: qsTr("Not counted: %1 recent files (%2, newer than the rule's minimum age, kept because a program may still use them), %3 protected settings or credentials, %4 links not followed, %5 cloud files not opened.")
            .arg(Format.count(root.recentFiles)).arg(Format.bytes(root.recentBytes)).arg(Format.count(root.protectedFiles)).arg(Format.count(root.linksSkipped)).arg(Format.count(root.placeholders))
        color: Theme.textMuted; font.pixelSize: Theme.caption; width: parent.width
    }
    UiText { visible: root.reason !== "" && !root.guidanceOnly; text: root.reason; color: Theme.warning; width: parent.width; wrapMode: Text.WrapAnywhere }
    UiText { visible: root.guidance !== ""; text: root.guidance; color: root.guidanceOnly ? Theme.textPrimary : Theme.textSecondary; width: parent.width }
    UiText { visible: root.roots !== ""; text: root.roots; mono: true; color: Theme.textSecondary; width: parent.width; wrapMode: Text.WrapAnywhere }
    UiText {
        text: root.processes ? qsTr("%1 While %2 runs, files it has open are skipped.").arg(root.provenance).arg(root.processes) : root.provenance
        color: Theme.textMuted; font.pixelSize: Theme.caption; width: parent.width
    }
    Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
}
