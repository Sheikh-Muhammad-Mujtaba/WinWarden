import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
Panel {
    id: root
    objectName: "findingDetails"
    required property var app
    property var entry: ({})
    property bool ignored: !!entry.ignored
    readonly property bool trusted: !!entry.trusted
    readonly property bool publishedMatch: entry.verdict === "known_malicious" || entry.tier === "vuln-driver" || (entry.rule || "").indexOf("published-") === 0
    readonly property bool canTrust: !!entry.localFile && /^[a-f0-9]{64}$/.test(entry.sha256 || "") && !publishedMatch
    signal dismissed()
    padding: Theme.spacing16
    RowLayout { Layout.fillWidth: true
        UiText { text: qsTr("Finding details"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        IconButton { iconName: "x"; label: qsTr("Close finding details"); onClicked: root.dismissed() }
    }
    Badge { text: root.trusted ? qsTr("Trusted by you") : root.entry.severity || qsTr("Info"); kind: root.trusted ? "success" : root.entry.severity || "Info" }
    InlineBanner {
        objectName: "trustState"; Layout.fillWidth: true; visible: root.trusted || !!root.entry.trustConflict
        kind: root.entry.trustConflict ? "warning" : "success"
        text: root.entry.trustConflict ? qsTr("You marked this content safe on %1, but it now matches a published indicator. Review it again.").arg(root.entry.trustedUtc || "")
            : qsTr("Marked safe by you on %1%2. It stays recorded; trust covers these exact contents only.").arg(root.entry.trustedUtc || "").arg(root.entry.trustNote ? " · " + root.entry.trustNote : "")
    }
    UiText { text: root.entry.rule || root.entry.indicator || ""; font.weight: Theme.medium; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: Format.nativePath(root.entry.path || ""); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: qsTr("Evidence"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    UiText { text: [root.entry.evidence, root.entry.verdict, root.entry.tier].filter(Boolean).join(" · "); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: root.entry.explanation || qsTr("Review this artifact alongside the recorded rule and coverage."); Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: root.entry.source || ""; visible: text !== ""; color: Theme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    UiText { text: qsTr("SHA-256"); color: Theme.textMuted; font.pixelSize: Theme.caption; visible: !!root.entry.sha256 }
    UiText { text: root.entry.sha256 || ""; mono: true; visible: text !== ""; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
    Flow {
        Layout.fillWidth: true; spacing: Theme.spacing8; visible: !!root.entry.sha256
        AppButton { text: qsTr("Copy hash"); iconName: "copy"; size: "sm"; onClicked: root.app.scanner.ui.copyText(root.entry.sha256) }
        AppButton { objectName: "virusTotalLookup"; text: qsTr("Look up on VirusTotal"); iconName: "external-link"; size: "sm"; tip: qsTr("Opens your browser; the hash is sent to VirusTotal"); onClicked: root.app.lookupVirusTotal(root.entry.sha256) }
    }
    UiText { text: qsTr("Recommended next step"); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true }
    UiText { text: root.entry.severity === "High" ? qsTr("Review the published content match and provenance. If the file is unexpected, consider quarantine before deletion.") : qsTr("Check the artifact and explanation before acting. A heuristic or indicator match alone does not establish compromise."); Layout.fillWidth: true }
    Flow {
        Layout.fillWidth: true; spacing: Theme.spacing8
        AppButton { text: root.ignored ? qsTr("Unignore") : qsTr("Ignore finding"); iconName: root.ignored ? "rotate-ccw" : "check"; enabled: !root.app.busy; onClicked: root.app.disposition(root.entry.id, !root.ignored) }
        AppButton { objectName: "markSafe"; text: qsTr("Mark as safe"); iconName: "shield-check"; visible: root.canTrust && !root.trusted; enabled: !root.app.busy; tip: qsTr("Trust these exact contents in future scans"); onClicked: root.app.markSafe([root.entry]) }
        AppButton { objectName: "removeTrust"; text: qsTr("Remove trust"); iconName: "rotate-ccw"; visible: root.trusted; enabled: !root.app.busy; onClicked: root.app.revokeTrust(root.entry.sha256) }
        AppButton { text: qsTr("Quarantine"); iconName: "archive"; visible: !!root.entry.localFile; enabled: root.app.response.supported && !root.app.busy; onClicked: root.app.respond(root.entry.id, "quarantine") }
        AppButton { text: qsTr("Delete file"); iconName: "trash-2"; variant: "danger"; visible: !!root.entry.localFile; enabled: root.app.response.supported && !root.app.busy; onClicked: root.app.respond(root.entry.id, "permanent_delete") }
    }
}
