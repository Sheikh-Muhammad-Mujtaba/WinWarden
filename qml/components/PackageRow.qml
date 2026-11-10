import QtQuick
import QtQuick.Layouts
import ".."
import "Format.js" as Format
// One flagged package: static evidence only. Heuristic rows say "needs review" and
// never "malicious"; only an exact offline-list match is labelled as a match.
Column {
    id: root
    required property var app
    required property var controller
    required property int index
    required property string path
    required property string packageName
    required property string version
    required property string ecosystem
    required property string owner
    required property string severity
    required property string verdict
    required property string rule
    required property string summary
    required property var signalList
    required property var installScripts
    required property var filesScanned
    required property var skipped
    required property bool partial
    required property bool ioc
    required property string iocReference
    required property var findingIds
    required property bool project
    required property string note
    property bool expanded: false
    readonly property string ecosystemLabel: ecosystem === "npm" ? qsTr("npm") : ecosystem === "python" ? qsTr("Python") : qsTr("Editor extension")
    spacing: Theme.spacing4
    RowLayout {
        width: parent.width; spacing: Theme.spacing8
        UiText { text: root.packageName + (root.version ? "@" + root.version : ""); font.weight: Theme.medium; mono: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; Layout.fillWidth: true }
        Badge { text: root.ioc ? qsTr("Matches offline list") : root.severity === "medium" ? qsTr("Needs review") : qsTr("Weak signals only"); kind: root.ioc ? "High" : root.severity === "medium" ? "Medium" : "info" }
        IconButton { size: "sm"; iconName: root.expanded ? "chevron-down" : "chevron-right"; label: root.expanded ? qsTr("Hide signals") : qsTr("Show signals"); onClicked: root.expanded = !root.expanded }
        IconButton { size: "sm"; iconName: "external-link"; label: qsTr("Show in File Explorer"); onClicked: if (!root.controller.reveal(root.path)) root.app.notify(root.controller.status) }
        IconButton { size: "sm"; iconName: "copy"; label: qsTr("Copy path"); onClicked: root.app.scanner.ui.copyText(root.path) }
    }
    UiText { text: Format.nativePath(root.path); mono: true; width: parent.width; wrapMode: Text.WrapAnywhere }
    Flow {
        width: parent.width; spacing: Theme.spacing8
        Badge { text: root.ecosystemLabel; kind: "info"; iconName: "archive" }
        Badge { visible: root.project; text: qsTr("Project manifest"); kind: "info" }
        Badge { visible: root.installScripts.length > 0; text: qsTr("Install script"); kind: "warning" }
        Badge { visible: root.partial; text: qsTr("Partly scanned"); kind: "warning" }
        Badge { visible: root.skipped > 0; text: qsTr("%1 files not read").arg(Format.count(root.skipped)); kind: "warning" }
    }
    UiText { text: root.summary; width: parent.width; color: Theme.textSecondary; wrapMode: Text.WordWrap }
    UiText {
        visible: root.ioc; width: parent.width; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.pixelSize: Theme.caption
        text: qsTr("List reference: %1. The match identifies a package name and version, not whether it ran on this PC.").arg(root.iocReference)
    }
    Repeater {
        model: root.installScripts
        UiText { required property string modelData; width: root.width; text: modelData; mono: true; wrapMode: Text.WrapAnywhere; color: Theme.textSecondary; font.pixelSize: Theme.caption }
    }
    UiText {
        width: parent.width; color: Theme.textMuted; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap
        text: qsTr("%1 files read · %2 signals · %3").arg(Format.count(root.filesScanned)).arg(root.signalList.length).arg(root.note)
    }
    Repeater {
        model: root.expanded ? root.signalList : []
        Column {
            id: entry
            required property var modelData
            width: root.width; spacing: Theme.spacing4
            UiText { width: parent.width; font.weight: Theme.medium; wrapMode: Text.WordWrap; text: "[%1] %2".arg(entry.modelData.strength).arg(entry.modelData.rule) }
            UiText { width: parent.width; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap; text: entry.modelData.description }
            UiText { visible: entry.modelData.file !== ""; width: parent.width; mono: true; font.pixelSize: Theme.caption; wrapMode: Text.WrapAnywhere; text: qsTr("File: %1 · byte %2").arg(entry.modelData.file).arg(Format.count(entry.modelData.offset)) }
            UiText { width: parent.width; color: Theme.textSecondary; font.pixelSize: Theme.caption; wrapMode: Text.WrapAnywhere; text: entry.modelData.detail }
            UiText { visible: entry.modelData.excerpt !== ""; width: parent.width; mono: true; font.pixelSize: Theme.caption; wrapMode: Text.WrapAnywhere; color: Theme.textMuted; text: entry.modelData.excerpt }
        }
    }
    AppButton { visible: root.findingIds.length > 0; size: "sm"; text: qsTr("Open in Findings"); iconName: "shield"; onClicked: root.app.openPage("FindingsPage") }
    UiText { text: qsTr("Owner: %1").arg(root.owner); mono: true; color: Theme.textMuted; font.pixelSize: Theme.caption; width: parent.width; wrapMode: Text.WrapAnywhere }
    Rectangle { width: parent.width; height: Theme.hairline; color: Theme.border }
}
