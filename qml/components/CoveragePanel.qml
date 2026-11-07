import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
Panel {
    id: root
    required property var report
    UiText { text: qsTr("Coverage"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
    UiText { visible: !(root.report.coverage || []).length; text: qsTr("Coverage appears when a check finishes. Skipped and unreadable items are never counted as clean."); color: Theme.textSecondary; Layout.fillWidth: true }
    ListView {
        id: coverage
        Layout.fillWidth: true; Layout.preferredHeight: Math.min(contentHeight, Theme.shortTableHeight)
        visible: count > 0; clip: true; reuseItems: true
        spacing: Theme.spacing12
        ScrollBar.vertical: AppScrollBar {}
        model: root.report.coverage || []
        delegate: RowLayout {
            width: coverage.width
            required property var modelData
            Layout.fillWidth: true; spacing: Theme.spacing12
            Badge { text: modelData.state || ""; kind: modelData.state === "completed" ? "success" : "warning" }
            ColumnLayout { Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: modelData.check || ""; font.weight: Theme.medium; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                UiText { text: modelData.reason || ""; color: Theme.textSecondary; font.pixelSize: Theme.caption; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
            }
        }
    }
}
