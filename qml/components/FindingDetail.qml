import QtQuick
import QtQuick.Layouts
import ".."
Panel {
    id: root
    objectName: "findingDetails"
    required property var app
    property var entry: ({})
    property bool ignored: !!entry.ignored
    signal dismissed()
    padding: Theme.spacing16
    RowLayout { Layout.fillWidth: true
        UiText { text: qsTr("Finding details"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        IconButton { iconName: "x"; label: qsTr("Close finding details"); onClicked: root.dismissed() }
    }
    Badge { text: root.entry.severity || qsTr("Info"); kind: root.entry.severity || "Info" }
    UiText { text: root.entry.rule || root.entry.indicator || ""; font.weight: Theme.medium; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: root.entry.path || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: qsTr("Evidence"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    UiText { text: [root.entry.evidence, root.entry.verdict, root.entry.tier].filter(Boolean).join(" · "); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: root.entry.explanation || qsTr("Review this artifact alongside the recorded rule and coverage."); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: root.entry.source || ""; visible: text !== ""; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: qsTr("SHA-256"); color: Theme.textMuted; font.pixelSize: Theme.caption; visible: !!root.entry.sha256 }
    UiText { text: root.entry.sha256 || ""; mono: true; visible: text !== ""; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    AppButton { text: qsTr("Copy hash"); iconName: "copy"; size: "sm"; visible: !!root.entry.sha256; onClicked: root.app.scanner.ui.copyText(root.entry.sha256) }
    UiText { text: qsTr("Recommended next step"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    UiText { text: root.entry.severity === "High" ? qsTr("Review the published content match and provenance. If the file is unexpected, consider quarantine before deletion.") : qsTr("Check the artifact and explanation before acting. A heuristic or indicator match alone does not establish compromise."); Layout.fillWidth: true }
    Flow {
        Layout.fillWidth: true; spacing: Theme.spacing8
        AppButton { text: root.ignored ? qsTr("Unignore") : qsTr("Ignore finding"); iconName: root.ignored ? "rotate-ccw" : "check"; enabled: !root.app.busy; onClicked: root.app.disposition(root.entry.id, !root.ignored) }
        AppButton { text: qsTr("Quarantine"); iconName: "archive"; visible: !!root.entry.localFile; enabled: root.app.response.supported && !root.app.busy; onClicked: root.app.respond(root.entry.id, "quarantine") }
        AppButton { text: qsTr("Delete file"); iconName: "trash-2"; variant: "danger"; visible: !!root.entry.localFile; enabled: root.app.response.supported && !root.app.busy; onClicked: root.app.respond(root.entry.id, "permanent_delete") }
    }
}
