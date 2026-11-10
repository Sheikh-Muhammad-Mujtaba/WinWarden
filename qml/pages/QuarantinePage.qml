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
    PageHeader { title: qsTr("Quarantine"); description: qsTr("Verified encrypted recovery copies. Restore only after reviewing the original evidence."); Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        AppButton { text: qsTr("Refresh vault"); iconName: "refresh-cw"; enabled: !page.app.busy; loading: page.app.response.busy; onClicked: page.app.response.refresh() }
        Item { Layout.fillWidth: true }
        Badge { text: qsTr("%1 records").arg(page.app.response.entries.length); iconName: "archive" }
    }
    InlineBanner { Layout.fillWidth: true; text: page.app.response.status }
    Panel {
        Layout.fillWidth: true
        EmptyState { visible: page.app.response.entries.length === 0; Layout.fillWidth: true; iconName: "archive"; title: qsTr("Nothing in quarantine"); description: qsTr("Quarantine an eligible saved file from Findings. The app verifies its identity and hash before moving it.") }
        ListView {
            id: vault
            Layout.fillWidth: true; Layout.preferredHeight: Theme.tableHeight
            visible: count > 0; clip: true; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            model: page.app.response.entries
            delegate: ColumnLayout {
                width: vault.width
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing12
                RowLayout { Layout.fillWidth: true
                    AppIcon { name: "archive" }
                    UiText { text: Format.nativePath(modelData.path || qsTr("Vault record")); mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                    Badge { text: modelData.state || ""; kind: modelData.state === "recovery_required" ? "warning" : "info" }
                }
                UiText { text: modelData.sha256 || ""; mono: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                UiText { text: modelData.detail || ""; Layout.fillWidth: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere }
                RowLayout {
                    AppButton { text: qsTr("Restore to…"); iconName: "rotate-ccw"; enabled: !page.app.busy && (modelData.state === "stored" || modelData.state === "recovery_required"); onClicked: page.app.respond(modelData.findingId, "restore") }
                    AppButton { text: qsTr("Delete vault copy"); iconName: "trash-2"; variant: "danger"; enabled: !page.app.busy && (modelData.state === "stored" || modelData.state === "restored"); onClicked: page.app.deleteVault(modelData.id) }
                    AppButton { text: qsTr("Copy hash"); iconName: "copy"; size: "sm"; enabled: !!modelData.sha256; onClicked: page.app.scanner.ui.copyText(modelData.sha256) }
                }
                Item { implicitHeight: Theme.spacing8 }
            }
        }
    }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("Action journal"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { visible: page.app.response.journal.length === 0; text: qsTr("Confirmed actions and refusals appear here."); color: Theme.textSecondary; Layout.fillWidth: true }
        ListView {
            id: journal
            Layout.fillWidth: true; Layout.preferredHeight: Theme.shortTableHeight
            visible: count > 0; clip: true; reuseItems: true
            ScrollBar.vertical: AppScrollBar {}
            model: page.app.response.journal
            delegate: ColumnLayout {
                width: journal.width
                required property var modelData
                Layout.fillWidth: true; spacing: Theme.spacing4
                UiText { text: [modelData.action,modelData.state,Format.date(modelData.updated)].join(" · "); font.weight: Theme.medium; Layout.fillWidth: true }
                UiText { text: modelData.detail || ""; Layout.fillWidth: true; color: Theme.textSecondary; wrapMode: Text.WrapAnywhere }
            }
        }
    }
    UiText { text: qsTr("Restore never overwrites an existing path. Permanent deletion cannot be undone and is not secure erasure."); color: Theme.textMuted; font.pixelSize: Theme.caption; Layout.fillWidth: true; bottomPadding: Theme.spacing24 }
}
