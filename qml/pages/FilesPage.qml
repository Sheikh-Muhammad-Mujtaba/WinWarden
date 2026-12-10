import QtQuick
import QtQuick.Layouts
import ".."
import "../components"
import "../components/Format.js" as Format
PageFrame {
    id: page
    required property var app
    compact: app.width < Theme.compact
    PageHeader { title: qsTr("Files"); description: qsTr("Inspect the current inventory. Select a row for details or copy its content hash."); Layout.fillWidth: true }
    DirectoryTreePanel { app: page.app; Layout.fillWidth: true }
    FileTable { app: page.app; Layout.fillWidth: true }
    Panel {
        Layout.fillWidth: true
        UiText { text: qsTr("File formats"); font.pixelSize: Theme.subtitle; font.weight: Theme.medium; Layout.fillWidth: true }
        UiText { text: qsTr("Counts cover the whole current inventory, including files outside the bounded live preview."); color: Theme.textSecondary; Layout.fillWidth: true }
        Repeater {
            model: page.app.scanner.extensionStatsModel
            RowLayout {
                required property string extension
                required property var discovered
                required property var completed
                required property var skipped
                required property var failed
                required property var hashed
                Layout.fillWidth: true
                Tag { text: extension || qsTr("No extension"); iconName: "file-text" }
                UiText { Layout.fillWidth: true; text: qsTr("%1 discovered · %2 processed · %3 hashed · %4 skipped · %5 failed").arg(Format.count(discovered)).arg(Format.count(completed)).arg(Format.count(hashed)).arg(Format.count(skipped)).arg(Format.count(failed)); color: Theme.textSecondary }
            }
        }
    }
    Item { Layout.fillWidth: true; implicitHeight: Theme.spacing24 }
}
