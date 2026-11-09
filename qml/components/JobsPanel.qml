import QtQuick
import QtQuick.Layouts
import ".."
// Queue and recent results of read-only checks started from the Scan center.
Panel {
    id: root
    objectName: "jobsPanel"
    required property var app
    property int limit: 8
    readonly property var runner: app.scanner.jobs
    readonly property var rows: runner.jobs.slice(0, limit)
    function stateKind(state) {
        return state === "completed" ? "success" : state === "failed" ? "danger"
             : state === "running" || state === "queued" ? "info" : "warning"
    }
    RowLayout {
        Layout.fillWidth: true
        UiText { text: qsTr("Checks"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { visible: root.runner.queued > 0; text: qsTr("%1 waiting").arg(root.runner.queued); color: Theme.textSecondary; font.pixelSize: Theme.caption }
        AppButton { visible: root.runner.active; text: qsTr("Cancel all"); iconName: "square"; size: "sm"; variant: "danger"; onClicked: root.runner.cancelAll() }
    }
    UiText {
        visible: root.rows.length === 0; Layout.fillWidth: true; color: Theme.textMuted
        text: qsTr("Nothing has run yet. Checks start only when you press Start.")
    }
    Repeater {
        model: root.rows
        RowLayout {
            required property var modelData
            Layout.fillWidth: true; spacing: Theme.spacing12
            Badge { text: modelData.state; kind: root.stateKind(modelData.state) }
            ColumnLayout {
                Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: modelData.target ? qsTr("%1 · %2").arg(modelData.name).arg(modelData.target) : modelData.name; font.weight: Theme.medium; Layout.fillWidth: true; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
                UiText { text: [modelData.profile, modelData.message].filter(Boolean).join(" · "); color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; maximumLineCount: 2; elide: Text.ElideRight }
            }
            AppButton {
                visible: modelData.state === "queued" || modelData.state === "running"
                text: modelData.state === "running" ? qsTr("Stop") : qsTr("Remove"); size: "sm"; iconName: "x"
                onClicked: root.runner.cancelJob(modelData.id)
            }
        }
    }
}
