import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ApplicationWindow {
    id: root
    width: Math.min(1280, Math.max(360, Screen.desktopAvailableWidth - 32))
    height: Math.min(840, Math.max(360, Screen.desktopAvailableHeight - 64))
    minimumWidth: 360
    minimumHeight: 360
    visible: true
    title: "ZeroDay Scanner"
    required property var scanner
    required property bool storageReady
    required property string storageMessage
    required property string storagePath
    readonly property var scan: root.scanner
    readonly property var investigation: root.scan.investigation
    readonly property var response: root.scan.response
    property bool darkMode: root.scan.darkTheme
    onDarkModeChanged: root.scan.darkTheme = darkMode
    property int currentPage: 0
    readonly property bool compact: width < 1050
    readonly property bool narrow: viewport.availableWidth < 600
    readonly property int gutter: width < 600 ? 12 : 24
    readonly property color paper: darkMode ? "#061322" : "#eef5ff"
    readonly property color surface: darkMode ? "#0b1c31" : "#ffffff"
    readonly property color elevated: darkMode ? "#10243c" : "#f9fbff"
    readonly property color ink: darkMode ? "#f4fbff" : "#0b1735"
    readonly property color muted: darkMode ? "#aab8d0" : "#5c6b86"
    readonly property color stroke: darkMode ? "#203a5d" : "#d8e5f7"
    readonly property color accent: "#1ee8ff"
    readonly property color sidebar: "#061226"
    readonly property color blue: "#1d6bff"
    readonly property color green: "#22d58d"
    readonly property color purple: "#9258ff"
    readonly property color alert: "#ffb743"
    readonly property color danger: "#f15d6a"
    readonly property var pages: [
        {name: "Overview", icon: "home", eyebrow: "LOCAL EVIDENCE WORKSPACE", title: "Know what was checked.",
         copy: "Scan a folder or an entire local drive, inspect browser and registry evidence, and review coverage."},
        {name: "Files", icon: "file", eyebrow: "FILESYSTEM INVENTORY", title: "Every file, accounted for.",
         copy: "Extension counts, hash coverage, skipped files, and failed reads update during a scan."},
        {name: "Findings", icon: "shield", eyebrow: "EVIDENCE & RESPONSE", title: "Review before you act.",
         copy: "Published indicator matches and local review rules retain their evidence and provenance."},
        {name: "Network", icon: "network", eyebrow: "COMMUNICATIONS", title: "See the connection.",
         copy: "Capture a passive local socket snapshot and inspect listeners, connections, and endpoints."},
        {name: "Quarantine", icon: "lock", eyebrow: "CONTROLLED RESPONSE", title: "Keep recovery possible.",
         copy: "Quarantined files and their original metadata will be managed here."},
        {name: "History", icon: "history", eyebrow: "LOCAL MEMORY", title: "Recognize what returns.",
         copy: "Content hashes link repeat observations without turning history into a malware verdict."},
        {name: "Settings", icon: "settings", eyebrow: "YOUR WORKSPACE", title: "Local by design.",
         copy: "Choose appearance and inspect the local storage status."}
    ]
    readonly property var activePage: pages[currentPage]
    onCurrentPageChanged: {
        if (viewport.contentItem) viewport.contentItem.contentY = 0
    }
    color: paper
    font.family: "Segoe UI"
    font.pixelSize: 14
    palette.window: paper
    palette.windowText: ink
    palette.base: surface
    palette.text: ink
    palette.button: surface
    palette.buttonText: ink
    palette.highlight: accent
    palette.highlightedText: darkMode ? "#111b20" : "#ffffff"

    function formatCount(value) {
        return Number(value).toLocaleString(Qt.locale(), "f", 0)
    }

    function formatBytes(value) {
        var bytes = Number(value)
        if (bytes < 1024) return formatCount(bytes) + " B"
        var units = ["KB", "MB", "GB", "TB"]
        var size = bytes / 1024
        var index = 0
        while (size >= 1024 && index < units.length - 1) {
            size = size / 1024
            index = index + 1
        }
        return size.toLocaleString(Qt.locale(), "f", size >= 100 ? 0 : 1) + " " + units[index]
    }

    FolderDialog {
        id: folderDialog
        title: "Choose a folder to scan"
        onAccepted: root.scan.setRootFromUrl(folderDialog.selectedFolder)
    }
    FileDialog {
        id: exportDialog
        title: "Export selected scan report"
        fileMode: FileDialog.SaveFile
        nameFilters: ["JSON report (*.json)"]
        defaultSuffix: "json"
        onAccepted: root.investigation.exportReport(selectedFile)
    }
    FileDialog {
        id: geoDialog
        title: "Import licensed offline IP location data"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Offline geo JSON (*.json)"]
        onAccepted: root.investigation.importGeo(selectedFile)
    }
    FileDialog {
        id: restoreDialog
        title: "Choose a new restore filename"
        fileMode: FileDialog.SaveFile
        onAccepted: responseDialog.restoreDestination = selectedFile
    }
    Dialog {
        id: forgetDialog
        objectName: "forgetConfirmation"
        parent: Overlay.overlay
        modal: true
        width: Math.min(root.width - 24, 560)
        implicitHeight: 360
        height: Math.min(root.height - 24, implicitHeight)
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        title: "Forget selected scan metadata?"
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: ScrollView {
            id: forgetScroll
            contentWidth: availableWidth
            clip: true
            PlainLabel {
                width: forgetScroll.availableWidth
                text: "This removes this scan's findings, observations and ignore decisions from the local database. Scanned files are unchanged. Scans with response journals are protected.\n\n" + (root.investigation.report.id || "")
                color: root.ink
                wrapMode: Text.WrapAnywhere
            }
        }
        onAccepted: root.investigation.forgetScan(root.investigation.report.id)
    }
    Dialog {
        id: responseDialog
        objectName: "responseConfirmation"
        parent: Overlay.overlay
        modal: true
        width: Math.min(root.width - 24, 680)
        height: Math.min(root.height - 24, 520)
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        property url restoreDestination: ""
        title: root.response.selection.action === "permanent_delete" ? "Confirm permanent deletion" : root.response.selection.action === "restore" ? "Restore verified content" : "Quarantine selected file"
        onOpened: { deleteAcknowledgement.checked = false; restoreDestination = "" }
        contentItem: ScrollView {
            id: responseScroll
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: responseScroll.availableWidth
                spacing: 12
                PlainLabel { text: root.response.selection.action === "permanent_delete" ? "This removes the selected file entry. It cannot be undone here and is not secure erasure." : root.response.selection.action === "restore" ? "Choose a new local path. Existing files are never overwritten. Restored content uses restricted permissions with execution withheld; the encrypted vault copy remains." : "The app verifies identity and SHA-256, encrypts and verifies a recovery copy, then removes the original. Changed, protected, linked, or inaccessible files are refused."; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                TextArea { textFormat: TextEdit.PlainText; text: root.response.selection.path || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; Layout.fillWidth: true; Accessible.name: "Exact selected file path" }
                TextArea { textFormat: TextEdit.PlainText; text: root.response.selection.sha256 || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; Layout.fillWidth: true; Accessible.name: "Expected SHA-256" }
                Button { visible: root.response.selection.action === "restore"; text: "Choose restore destination…"; onClicked: restoreDialog.open() }
                PlainLabel { visible: root.response.selection.action === "restore"; text: responseDialog.restoreDestination.toString(); color: root.ink; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                CheckBox { id: deleteAcknowledgement; visible: root.response.selection.action === "permanent_delete"; text: "I understand this deletion is permanent"; Layout.fillWidth: true; contentItem: PlainLabel { text: deleteAcknowledgement.text; leftPadding: deleteAcknowledgement.indicator.width + 8; color: root.ink; wrapMode: Text.WordWrap } }
            }
        }
        footer: DialogButtonBox {
            Button { text: "Cancel"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                text: root.response.selection.action === "permanent_delete" ? "Delete permanently" : root.response.selection.action === "restore" ? "Restore file" : "Quarantine file"
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                enabled: !root.response.busy && (root.response.selection.action !== "permanent_delete" || deleteAcknowledgement.checked) && (root.response.selection.action !== "restore" || responseDialog.restoreDestination.toString().length > 0)
            }
            onAccepted: responseDialog.accept()
            onRejected: responseDialog.reject()
        }
        onAccepted: root.response.execute(root.response.selection.path, root.response.selection.sha256, restoreDestination)
    }

    component PlainLabel: Label { readonly property bool plainDataLabel: true; textFormat: Text.PlainText }

    component MetricCard: Rectangle {
        id: metricCard
        required property string caption
        required property string value
        required property string detail
        property string iconKind: "file"
        property color tone: root.blue
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: Math.max(112, metricContent.implicitHeight + 36)
        color: root.surface
        border.color: root.stroke
        radius: 18
        Accessible.role: Accessible.StaticText
        Accessible.name: caption + ": " + value + ". " + detail
        RowLayout {
            id: metricContent
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14
            Rectangle {
                Layout.preferredWidth: 58
                Layout.preferredHeight: 58
                radius: 20
                color: Qt.rgba(metricCard.tone.r, metricCard.tone.g, metricCard.tone.b, 0.13)
                NavIcon { anchors.centerIn: parent; kind: metricCard.iconKind; lineColor: metricCard.tone }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                PlainLabel { text: metricCard.caption; color: root.muted; font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 0.8; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                PlainLabel { text: metricCard.value; color: root.ink; font.pixelSize: 30; font.weight: Font.Bold; Layout.fillWidth: true; fontSizeMode: Text.Fit; minimumPixelSize: 18 }
                PlainLabel { text: metricCard.detail; color: root.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            }
        }
    }

    component InfoPanel: Frame {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: root.narrow ? 16 : 24
        background: Rectangle {
            color: root.surface
            radius: 18
            border.color: root.stroke
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: parent.radius - 1
                color: "transparent"
                border.color: root.darkMode ? "#183152" : "#ffffff"
                opacity: root.darkMode ? 0.4 : 0.7
            }
        }
    }

    component ActionTile: Button {
        id: actionTile
        required property string title
        required property string detail
        required property string iconKind
        property color tone: root.blue
        signal activated()
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: Math.max(86, actionContent.implicitHeight + 28)
        padding: 14
        hoverEnabled: true
        opacity: enabled ? 1 : 0.5
        onClicked: activated()
        background: Rectangle {
            radius: 16
            color: actionTile.down ? Qt.rgba(actionTile.tone.r, actionTile.tone.g, actionTile.tone.b, 0.2)
                 : actionTile.hovered ? Qt.rgba(actionTile.tone.r, actionTile.tone.g, actionTile.tone.b, 0.13) : root.elevated
            border.width: actionTile.activeFocus ? 2 : 1
            border.color: actionTile.activeFocus || actionTile.hovered ? actionTile.tone : root.stroke
        }
        Accessible.role: Accessible.Button
        Accessible.name: title + ". " + detail
        contentItem: RowLayout {
            id: actionContent
            spacing: 14
            Rectangle {
                Layout.preferredWidth: 54
                Layout.preferredHeight: 54
                radius: 18
                color: Qt.rgba(actionTile.tone.r, actionTile.tone.g, actionTile.tone.b, 0.15)
                NavIcon { anchors.centerIn: parent; kind: actionTile.iconKind; lineColor: actionTile.tone }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                PlainLabel { text: actionTile.title; color: root.ink; font.pixelSize: 16; font.weight: Font.Bold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                PlainLabel { text: actionTile.detail; color: root.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            }
            PlainLabel { text: "→"; color: actionTile.tone; font.pixelSize: 24; font.weight: Font.Bold }
        }
    }

    component NavIcon: Canvas {
        id: navIcon
        required property string kind
        property color lineColor: root.accent
        implicitWidth: 24
        implicitHeight: 24
        onLineColorChanged: requestPaint()
        onKindChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height
            ctx.reset()
            ctx.clearRect(0, 0, w, h)
            ctx.strokeStyle = lineColor
            ctx.fillStyle = lineColor
            ctx.lineWidth = 2
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            if (kind === "home") {
                ctx.beginPath(); ctx.moveTo(w*0.18,h*0.50); ctx.lineTo(w*0.50,h*0.22); ctx.lineTo(w*0.82,h*0.50); ctx.stroke()
                ctx.beginPath(); ctx.rect(w*0.28,h*0.48,w*0.44,h*0.34); ctx.stroke()
            } else if (kind === "shield") {
                ctx.beginPath(); ctx.moveTo(w*0.50,h*0.16); ctx.lineTo(w*0.78,h*0.28); ctx.lineTo(w*0.72,h*0.62); ctx.quadraticCurveTo(w*0.63,h*0.78,w*0.50,h*0.86); ctx.quadraticCurveTo(w*0.37,h*0.78,w*0.28,h*0.62); ctx.lineTo(w*0.22,h*0.28); ctx.closePath(); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(w*0.38,h*0.52); ctx.lineTo(w*0.47,h*0.62); ctx.lineTo(w*0.65,h*0.42); ctx.stroke()
            } else if (kind === "network") {
                ctx.beginPath(); ctx.arc(w*0.50,h*0.50,w*0.28,0,Math.PI*2); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(w*0.50,h*0.16); ctx.lineTo(w*0.50,h*0.84); ctx.moveTo(w*0.16,h*0.50); ctx.lineTo(w*0.84,h*0.50); ctx.stroke()
            } else if (kind === "lock") {
                ctx.beginPath(); ctx.rect(w*0.25,h*0.44,w*0.50,h*0.36); ctx.stroke()
                ctx.beginPath(); ctx.arc(w*0.50,h*0.45,w*0.18,Math.PI,Math.PI*2); ctx.stroke()
            } else if (kind === "history") {
                ctx.beginPath(); ctx.arc(w*0.50,h*0.50,w*0.31,0.1,Math.PI*1.82); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(w*0.50,h*0.32); ctx.lineTo(w*0.50,h*0.52); ctx.lineTo(w*0.64,h*0.61); ctx.stroke()
            } else {
                ctx.beginPath(); ctx.moveTo(w*0.28,h*0.18); ctx.lineTo(w*0.62,h*0.18); ctx.lineTo(w*0.76,h*0.32); ctx.lineTo(w*0.76,h*0.82); ctx.lineTo(w*0.28,h*0.82); ctx.closePath(); ctx.stroke()
                ctx.beginPath(); ctx.moveTo(w*0.40,h*0.48); ctx.lineTo(w*0.64,h*0.48); ctx.moveTo(w*0.40,h*0.62); ctx.lineTo(w*0.58,h*0.62); ctx.stroke()
            }
        }
    }

    component BrandMark: Image {
        width: 56
        height: 56
        source: "qrc:/brand/zeroday-mark.png"
        fillMode: Image.PreserveAspectFit
        mipmap: true
        Accessible.role: Accessible.Graphic
        Accessible.name: "ZeroDay Scanner original shield logo"
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            id: sidebarPanel
            objectName: "sidebar"
            visible: !root.compact
            Layout.preferredWidth: 246
            Layout.fillHeight: true
            color: root.sidebar
            clip: true
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 170
                opacity: 0.36
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 1; color: "#1168ff" }
                }
            }
            ScrollView {
                id: sidebarScroll
                anchors.fill: parent
                anchors.margins: 18
                contentWidth: availableWidth
                contentHeight: sidebarContent.implicitHeight
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                clip: true
                ColumnLayout {
                    id: sidebarContent
                    width: sidebarScroll.availableWidth
                    height: Math.max(implicitHeight, sidebarScroll.availableHeight)
                    spacing: 10
                    Image {
                        objectName: "sidebarLogo"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 84
                        source: "qrc:/brand/zeroday-logo.png"
                        fillMode: Image.PreserveAspectFit
                        mipmap: true
                        Accessible.name: "ZeroDay Scanner"
                        Accessible.role: Accessible.Graphic
                    }
                    PlainLabel { text: "Evidence before action"; color: "#b9c8df"; Layout.bottomMargin: 12 }
                    Repeater {
                        model: root.pages
                        delegate: Button {
                            id: navButton
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            implicitHeight: 52
                            text: modelData.name
                            hoverEnabled: true
                            Accessible.name: "Open " + modelData.name
                            onClicked: root.currentPage = index
                            contentItem: RowLayout {
                                spacing: 12
                                NavIcon {
                                    Layout.leftMargin: 14
                                    kind: navButton.modelData.icon
                                    lineColor: root.currentPage === navButton.index ? "#ffffff" : "#c9d7ee"
                                }
                                PlainLabel {
                                    text: navButton.text
                                    color: root.currentPage === navButton.index ? "#ffffff" : "#d7e2f3"
                                    verticalAlignment: Text.AlignVCenter
                                    font.weight: root.currentPage === navButton.index ? Font.Bold : Font.DemiBold
                                    Layout.fillWidth: true
                                }
                            }
                            background: Rectangle {
                                color: root.currentPage === navButton.index ? "#1d6bff" : (navButton.hovered ? "#102a52" : "transparent")
                                radius: 10
                                border.width: parent.activeFocus ? 2 : 0
                                border.color: "#ffffff"
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 88
                        radius: 14
                        color: "#0c2446"
                        border.color: "#29466f"
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12
                            BrandMark { Layout.preferredWidth: 42; Layout.preferredHeight: 42 }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                PlainLabel { text: root.storageReady ? "Workspace ready" : "Storage unavailable"; color: "#f6fbff"; font.weight: Font.Bold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                PlainLabel { text: "Local inventory"; color: "#b8c8dc"; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            }
                            Rectangle { Layout.preferredWidth: 8; Layout.preferredHeight: 8; radius: 4; color: root.green }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 92
                        radius: 12
                        color: "#0a1b35"
                        border.color: "#223b61"
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 4
                            PlainLabel { text: "WINDOWS PREVIEW"; color: "#dce9ff"; font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 0.7 }
                            PlainLabel { text: "Scans are read-only. File actions require confirmation."; color: "#a9bad2"; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        }
                    }
                }
        }
        }

        ColumnLayout {
            objectName: "workspace"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.margins: root.gutter
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    BrandMark {
                        visible: root.compact
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 42
                    }
                    Rectangle {
                        visible: !root.compact
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 42
                        radius: 16
                        color: root.surface
                        border.color: root.stroke
                        NavIcon { anchors.centerIn: parent; kind: "home"; lineColor: root.ink }
                    }
                    PlainLabel { visible: !root.narrow; text: "Workspace"; color: root.muted; font.weight: Font.DemiBold }
                    PlainLabel { visible: !root.narrow; text: "/"; color: root.muted }
                    PlainLabel {
                        text: root.activePage.name
                        color: root.ink
                        font.weight: Font.Bold
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }
                }
                Button {
                    id: themeButton
                    implicitWidth: 48
                    implicitHeight: 42
                    text: root.darkMode ? "L" : "D"
                    Accessible.name: "Switch to " + (root.darkMode ? "light" : "dark") + " theme"
                    onClicked: root.darkMode = !root.darkMode
                    background: Rectangle { radius: 15; color: root.surface; border.color: root.stroke }
                    contentItem: PlainLabel { text: themeButton.text; color: root.ink; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: 18; font.weight: Font.Bold }
                }
                Rectangle {
                    visible: !root.compact
                    Layout.preferredWidth: 190
                    Layout.preferredHeight: 46
                    radius: 18
                    color: root.surface
                    border.color: root.stroke
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 10
                        Rectangle {
                            Layout.preferredWidth: 34
                            Layout.preferredHeight: 34
                            radius: 17
                            color: root.sidebar
                            PlainLabel { anchors.centerIn: parent; text: "CS"; color: "#ffffff"; font.weight: Font.Bold; font.pixelSize: 12 }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            PlainLabel { text: "CyberSheikh"; color: root.ink; font.weight: Font.Bold; font.pixelSize: 12 }
                            PlainLabel { text: "Administrator"; color: root.muted; font.pixelSize: 11 }
                        }
                    }
                }
            }
            ComboBox {
                id: compactNavigation
                objectName: "compactNavigation"
                implicitHeight: 44
                visible: root.compact
                Layout.fillWidth: true
                model: root.pages
                textRole: "name"
                currentIndex: root.currentPage
                onActivated: root.currentPage = currentIndex
                Accessible.name: "Workspace page"
                contentItem: PlainLabel {
                    text: compactNavigation.displayText
                    color: root.ink
                    leftPadding: 12
                    rightPadding: 36
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                indicator: PlainLabel {
                    text: "⌄"
                    color: root.ink
                    font.pixelSize: 22
                    x: compactNavigation.width - width - 14
                    y: (compactNavigation.height - height) / 2
                }
                background: Rectangle {
                    color: root.surface
                    radius: 10
                    border.color: compactNavigation.activeFocus ? root.blue : root.stroke
                    border.width: compactNavigation.activeFocus ? 2 : 1
                }
                delegate: ItemDelegate {
                    id: pageOption
                    required property var modelData
                    required property int index
                    width: compactNavigation.width
                    height: 44
                    highlighted: compactNavigation.highlightedIndex === index
                    contentItem: PlainLabel {
                        text: pageOption.modelData.name
                        color: pageOption.highlighted ? "#ffffff" : root.ink
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle { color: pageOption.highlighted ? root.blue : root.surface }
                }
            }

            ScrollView {
                id: viewport
                objectName: "viewport"
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                contentHeight: pageContent.implicitHeight
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical.policy: ScrollBar.AsNeeded
                clip: true
                ColumnLayout {
                    id: pageContent
                    objectName: "pageContent"
                    width: viewport.availableWidth
                    spacing: 20

                    Rectangle {
                        objectName: "hero"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: heroLayout.implicitHeight + (root.narrow ? 40 : 56)
                        radius: 18
                        clip: true
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: "#07142d" }
                            GradientStop { position: 0.55; color: "#0a1f46" }
                            GradientStop { position: 1; color: "#062b55" }
                        }
                        Canvas {
                            anchors.fill: parent
                            opacity: 0.45
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.reset()
                                ctx.strokeStyle = "rgba(30,232,255,0.35)"
                                ctx.lineWidth = 1
                                for (var i = 0; i < 12; i++) {
                                    var x = width * (0.38 + i * 0.05)
                                    var y = 24 + (i % 5) * 34
                                    ctx.beginPath()
                                    ctx.moveTo(x, y)
                                    ctx.lineTo(x + 54, y + 22)
                                    ctx.lineTo(x + 128, y + 22)
                                    ctx.stroke()
                                    ctx.beginPath()
                                    ctx.arc(x + 54, y + 22, 2.5, 0, Math.PI * 2)
                                    ctx.fillStyle = "rgba(30,232,255,0.8)"
                                    ctx.fill()
                                }
                            }
                        }
                        RowLayout {
                            id: heroLayout
                            anchors.fill: parent
                            anchors.margins: root.narrow ? 20 : 28
                            spacing: 20
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                Rectangle {
                                    implicitHeight: 34
                                    Layout.maximumWidth: heroLayout.width
                                    implicitWidth: heroPill.implicitWidth + 50
                                    radius: 17
                                    color: "#123456"
                                    border.color: "#1eebc2"
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 14
                                        Rectangle { Layout.preferredWidth: 9; Layout.preferredHeight: 9; radius: 5; color: root.green }
                                        PlainLabel { id: heroPill; text: root.activePage.eyebrow; color: "#45f3c6"; font.pixelSize: root.narrow ? 10 : 12; font.weight: Font.Bold; Layout.fillWidth: true; elide: Text.ElideRight }
                                    }
                                }
                                PlainLabel {
                                    text: root.activePage.title
                                    color: "#ffffff"
                                    font.pixelSize: root.narrow ? 28 : 38
                                    font.weight: Font.Bold
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                }
                                PlainLabel {
                                    text: root.activePage.copy
                                    color: "#dbe8ff"
                                    font.pixelSize: 16
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                }
                                Button {
                                    id: heroCta
                                    visible: root.currentPage === 0 || root.currentPage === 1
                                    objectName: "chooseFolderHero"
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 420
                                    implicitHeight: 54
                                    enabled: !root.scan.running
                                    text: "Choose a folder to scan  →"
                                    Accessible.name: "Choose a folder to start a read-only inventory scan"
                                    onClicked: folderDialog.open()
                                    contentItem: PlainLabel { text: heroCta.text; color: "#ffffff"; font.weight: Font.Bold; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                                    background: Rectangle {
                                        radius: 18
                                        gradient: Gradient {
                                            orientation: Gradient.Horizontal
                                            GradientStop { position: 0; color: "#20e5d0" }
                                            GradientStop { position: 1; color: "#455cff" }
                                        }
                                    }
                                }
                            }
                            Item {
                                visible: viewport.availableWidth > 1080
                                Layout.preferredWidth: 220
                                Layout.fillHeight: true
                                BrandMark { anchors.centerIn: parent; width: 148; height: 148 }

                            }
                        }
                    }

                    GridLayout {
                        objectName: "metricsGrid"
                        visible: root.currentPage === 0 || root.currentPage === 1
                        Layout.fillWidth: true
                        columns: width >= 840 ? 3 : 1
                        columnSpacing: 14
                        rowSpacing: 14
                        MetricCard { caption: "FILES DISCOVERED"; value: root.formatCount(root.scan.discovered); detail: root.scan.running ? "Scan in progress" : "No change"; iconKind: "file"; tone: root.blue }
                        MetricCard { caption: "HASHED"; value: root.formatCount(root.scan.hashed); detail: root.formatBytes(root.scan.bytesRead) + " read"; iconKind: "history"; tone: root.purple }
                        MetricCard { caption: "FINDINGS"; value: root.formatCount(root.scan.findingCount); detail: root.scan.findingCount === 0 ? "No heuristic findings" : "Needs review"; iconKind: "shield"; tone: root.green }
                    }

                    InfoPanel {
                        visible: root.currentPage === 0
                        ColumnLayout {
                            width: parent.width
                            spacing: 14
                            PlainLabel { text: "Choose a scan"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: "Local drives are detected automatically. Select a drive below to scan its full accessible contents."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            GridLayout {
                                columns: root.narrow ? 1 : 2
                                Layout.fillWidth: true
                                ComboBox {
                                    id: drivePicker
                                    objectName: "drivePicker"
                                    Layout.fillWidth: true
                                    enabled: !root.scan.running
                                    model: root.investigation.drives
                                    textRole: "root"
                                    displayText: currentIndex >= 0 && currentIndex < count ? model[currentIndex].root + "  " + model[currentIndex].name + " · " + model[currentIndex].kind : "No local drives detected"
                                    Accessible.name: "Detected local drives"
                                }
                                Button {
                                    text: "Select entire drive"
                                    enabled: !root.scan.running && drivePicker.currentIndex >= 0 && drivePicker.currentIndex < drivePicker.count && drivePicker.model[drivePicker.currentIndex].ready
                                    onClicked: root.scan.setDriveRoot(drivePicker.model[drivePicker.currentIndex].root)
                                }
                            }
                            Button { text: root.investigation.drivesBusy ? "Refreshing drives…" : "Refresh drives"; enabled: !root.investigation.drivesBusy; onClicked: root.investigation.refreshDrives() }
                            PlainLabel {
                                text: root.scan.selectedRoot.length > 0 ? "Selected scope: " + root.scan.selectedRoot : "Choose a folder or select a drive"
                                color: root.scan.selectedRoot.length > 0 ? root.ink : root.muted
                                font.family: "Cascadia Mono"
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }
                            GridLayout {
                                objectName: "actionsGrid"
                                Layout.fillWidth: true
                                columns: width >= 840 ? 3 : 1
                                columnSpacing: 14
                                rowSpacing: 14
                                ActionTile {
                                    objectName: "chooseFolder"
                                    enabled: !root.scan.running
                                    title: "Choose Folder"
                                    detail: "Browse and select a directory"
                                    iconKind: "file"
                                    tone: root.blue
                                    onActivated: folderDialog.open()
                                }
                                ActionTile {
                                    objectName: "startInventory"
                                    enabled: root.storageReady && root.scan.selectedRoot.length > 0 && !root.scan.running && !root.investigation.busy
                                    title: "Start Inventory"
                                    detail: "Scan for files and hashes"
                                    iconKind: "history"
                                    tone: root.purple
                                    onActivated: root.scan.startScan()
                                }
                                ActionTile {
                                    objectName: "cancelScan"
                                    enabled: root.scan.running
                                    title: "Cancel Scan"
                                    detail: "Stop current operation"
                                    iconKind: "lock"
                                    tone: root.muted
                                    onActivated: root.scan.cancelScan()
                                }
                            }
                            ProgressBar {
                                Layout.fillWidth: true
                                indeterminate: root.scan.running
                                from: 0
                                to: Math.max(1, root.scan.discovered)
                                value: root.scan.completed + root.scan.skipped + root.scan.failed
                            }
                            PlainLabel { text: root.scan.status; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { visible: root.scan.currentPath.length > 0; text: root.scan.currentPath; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                            PlainLabel {
                                text: "Read-only folder inventory. It stores SHA-256 history locally and never deletes or quarantines files."
                                color: root.muted
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 0 || root.currentPage === 1
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            PlainLabel { text: "File inventory"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel {
                                text: "Discovered " + root.formatCount(root.scan.discovered)
                                      + " · completed " + root.formatCount(root.scan.completed)
                                      + " · skipped " + root.formatCount(root.scan.skipped)
                                      + " · failed " + root.formatCount(root.scan.failed)
                                color: root.muted
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                            Rectangle {
                                visible: root.scan.discovered === 0
                                Layout.fillWidth: true
                                implicitHeight: 82
                                color: root.paper
                                radius: 8
                                border.color: root.stroke
                                PlainLabel {
                                    anchors.centerIn: parent
                                    text: "Choose a folder and start inventory to see extension counts."
                                    color: root.muted
                                    wrapMode: Text.WordWrap
                                    width: parent.width - 24
                                    horizontalAlignment: Text.AlignHCenter
                                }
                            }
                            Repeater {
                                model: root.scan.extensionStatsModel
                                delegate: GridLayout {
                                    id: extensionRow
                                    required property string extension
                                    required property var discovered
                                    required property var completed
                                    required property var skipped
                                    required property var failed
                                    required property var hashed
                                    required property var bytesRead
                                    Layout.fillWidth: true
                                    columns: root.narrow ? 1 : 3
                                    rowSpacing: 4
                                    PlainLabel {
                                        text: extensionRow.extension
                                        color: root.ink
                                        font.family: "Cascadia Mono"
                                        Layout.preferredWidth: root.narrow ? -1 : 130
                                        Layout.fillWidth: root.narrow
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    PlainLabel {
                                        text: root.formatCount(extensionRow.discovered) + " found"
                                        color: root.ink
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                    }
                                    PlainLabel {
                                        text: root.formatCount(extensionRow.hashed) + " hashed · " + root.formatBytes(extensionRow.bytesRead)
                                        color: root.muted
                                        font.pixelSize: 12
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 1
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            PlainLabel { text: "Recent observations"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(360, Math.max(100, contentHeight))
                                model: root.scan.fileObservationModel
                                clip: true
                                spacing: 8
                                delegate: Rectangle {
                                    id: observationRow
                                    required property string path
                                    required property string extension
                                    required property string outcome
                                    required property string hashState
                                    required property string sha256
                                    required property string history
                                    required property string reason
                                    width: ListView.view.width
                                    implicitHeight: observationContent.implicitHeight + 18
                                    color: root.paper
                                    radius: 8
                                    border.color: root.stroke
                                    ColumnLayout {
                                        id: observationContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 10
                                        spacing: 4
                                        GridLayout {
                                            Layout.fillWidth: true
                                            columns: root.narrow ? 1 : 3
                                            PlainLabel { text: observationRow.extension; color: root.blue; font.family: "Cascadia Mono"; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                            PlainLabel { text: observationRow.outcome + " · " + observationRow.hashState; color: root.ink; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                            PlainLabel { text: observationRow.history; color: root.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        }
                                        PlainLabel {
                                            text: observationRow.path
                                            color: root.ink
                                            font.family: "Cascadia Mono"
                                            font.pixelSize: 12
                                            wrapMode: Text.WrapAnywhere
                                            Layout.fillWidth: true
                                        }
                                        PlainLabel {
                                            visible: observationRow.sha256.length > 0
                                            text: observationRow.sha256
                                            color: root.muted
                                            font.family: "Cascadia Mono"
                                            font.pixelSize: 11
                                            wrapMode: Text.WrapAnywhere
                                            Layout.fillWidth: true
                                        }
                                        Button { text: "Hash history"; visible: observationRow.sha256.length > 0; onClicked: { root.investigation.lookupHash(observationRow.sha256); root.currentPage = 5 } }
                                        PlainLabel {
                                            visible: observationRow.reason.length > 0
                                            text: observationRow.reason
                                            color: root.muted
                                            font.pixelSize: 12
                                            wrapMode: Text.WordWrap
                                            Layout.fillWidth: true
                                        }
                                    }
                                }
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 2
                        ColumnLayout {
                            width: parent.width
                            spacing: 14
                            PlainLabel { text: root.scan.findingCount === 0 ? "No review findings in this session" : root.formatCount(root.scan.findingCount) + " review findings"; color: root.ink; font.pixelSize: 22; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: "Latest 1,000 file findings are shown here. Review the rule and evidence before responding. Published sample hashes differ from heuristic review findings and vulnerable-driver matches."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(460, Math.max(120, contentHeight))
                                model: root.scan.findingModel
                                clip: true
                                spacing: 10
                                delegate: Rectangle {
                                    id: findingRow
                                    required property string id
                                    required property string path
                                    required property string rule
                                    required property string evidence
                                    required property string verdict
                                    required property string explanation
                                    required property string sha256
                                    required property bool ignored
                                    width: ListView.view.width
                                    implicitHeight: findingContent.implicitHeight + 20
                                    color: findingRow.ignored ? (root.darkMode ? "#253033" : "#eef1ec") : root.paper
                                    radius: 8
                                    border.color: findingRow.ignored ? root.stroke : root.alert
                                    ColumnLayout {
                                        id: findingContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 10
                                        spacing: 6
                                        GridLayout {
                                            Layout.fillWidth: true
                                            columns: root.narrow ? 1 : 3
                                            PlainLabel { text: findingRow.ignored ? "IGNORED" : findingRow.verdict.toUpperCase(); color: findingRow.ignored ? root.muted : (root.darkMode ? root.alert : "#895500"); font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                            PlainLabel { text: findingRow.evidence + " · " + findingRow.rule; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                            Button { text: findingRow.ignored ? "Undo ignore" : "Ignore"; onClicked: root.scan.ignoreFinding(findingRow.id, !findingRow.ignored) }
                                        }
                                        PlainLabel { text: findingRow.explanation; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        PlainLabel { text: findingRow.path; color: root.ink; font.family: "Cascadia Mono"; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: findingRow.sha256; color: root.muted; font.family: "Cascadia Mono"; font.pixelSize: 11; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        Flow {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Button { text: "Quarantine…"; enabled: root.response.supported && !root.response.busy && !root.scan.running; onClicked: { if (root.response.selectAction(findingRow.id, "quarantine")) responseDialog.open() } }
                                            Button { text: "Delete permanently…"; enabled: root.response.supported && !root.response.busy && !root.scan.running; onClicked: { if (root.response.selectAction(findingRow.id, "permanent_delete")) responseDialog.open() } }
                                        }
                                    }
                                }
                            }
                            PlainLabel { text: root.response.status; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 3
                        ColumnLayout {
                            width: parent.width
                            spacing: 16
                            GridLayout {
                                Layout.fillWidth: true
                                columns: root.narrow ? 1 : 2
                                PlainLabel { text: "Process → connection → endpoint"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                Button { text: root.investigation.busy ? "Collecting…" : "Refresh snapshot"; enabled: root.storageReady && !root.investigation.busy; onClicked: root.scan.refreshNetworkSnapshot() }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: networkSummary.implicitHeight + 36
                                color: root.paper
                                radius: 8
                                border.color: root.stroke
                                GridLayout {
                                    id: networkSummary
                                    columns: root.narrow ? 1 : 3
                                    anchors.fill: parent
                                    anchors.margins: 18
                                    rowSpacing: 18
                                    columnSpacing: 18
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1
                                        implicitHeight: 90
                                        color: root.surface
                                        radius: 8
                                        border.color: root.stroke
                                        PlainLabel { anchors.centerIn: parent; text: "Local host"; color: root.ink; font.pixelSize: 18; font.weight: Font.DemiBold }
                                    }
                                    Rectangle { visible: !root.narrow; Layout.preferredWidth: 40; implicitHeight: 2; color: root.blue }
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 2
                                        implicitHeight: socketSummary.implicitHeight + 32
                                        color: root.surface
                                        radius: 8
                                        border.color: root.stroke
                                        ColumnLayout {
                                            id: socketSummary
                                            anchors.centerIn: parent
                                            width: parent.width - 24
                                            spacing: 8
                                            PlainLabel { text: root.formatCount(root.scan.networkCount) + " socket observations"; color: root.ink; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap }
                                            PlainLabel { text: "IPv4 / IPv6 TCP connections, listeners and UDP bindings. No requests or payloads are captured."; color: root.muted; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap }
                                        }
                                    }
                                }
                            }
                            Repeater {
                                model: root.investigation.report.module === "network" ? (root.investigation.report.observations || []).slice(0, 12) : []
                                delegate: Rectangle {
                                    id: graphEdge
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: edgeLayout.implicitHeight + 24
                                    color: root.elevated
                                    border.color: root.stroke
                                    radius: 8
                                    GridLayout {
                                        id: edgeLayout
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        columns: root.narrow ? 1 : 3
                                        PlainLabel { text: "PROCESS · PID " + graphEdge.modelData.pid + "\n" + (graphEdge.modelData.process || "Path unavailable"); color: root.ink; Layout.fillWidth: true; Layout.preferredWidth: 1; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: "→ " + graphEdge.modelData.protocol + " / " + graphEdge.modelData.state + "\n" + graphEdge.modelData.local; color: root.muted; Layout.fillWidth: true; Layout.preferredWidth: 1; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: "→ " + graphEdge.modelData.remote; color: root.ink; Layout.fillWidth: true; Layout.preferredWidth: 1; wrapMode: Text.WrapAnywhere }
                                    }
                                }
                            }
                            PlainLabel { text: "Communication paths show the first 12 observed sockets; the table below contains the snapshot. Request capture is not enabled."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: "Offline endpoint map"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.investigation.geoStatus; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Button { text: "Import offline locations…"; enabled: root.storageReady && !root.investigation.busy; onClicked: geoDialog.open() }
                            Canvas {
                                id: networkMap
                                objectName: "networkMap"
                                Layout.fillWidth: true
                                implicitHeight: Math.max(180, width / 2)
                                readonly property var points: root.investigation.report.module === "network" ? root.investigation.report.mapPoints || [] : []
                                onPointsChanged: requestPaint()
                                onWidthChanged: requestPaint()
                                onHeightChanged: requestPaint()
                                Connections { target: root; function onDarkModeChanged() { networkMap.requestPaint() } }
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.fillStyle = root.darkMode ? "#07172b" : "#eaf4ff"
                                    ctx.fillRect(0, 0, width, height)
                                    ctx.strokeStyle = root.stroke
                                    ctx.lineWidth = 0.5
                                    for (let lon = -180; lon <= 180; lon += 60) {
                                        let x = (lon + 180) / 360 * width
                                        ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke()
                                    }
                                    for (let lat = -60; lat <= 60; lat += 30) {
                                        let y = (90 - lat) / 180 * height
                                        ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(width, y); ctx.stroke()
                                    }
                                    ctx.fillStyle = root.darkMode ? "#213c58" : "#b9d3eb"
                                    const land = root.investigation.landPolygons
                                    for (let p = 0; p < land.length; p++) {
                                        const ring = land[p]
                                        ctx.beginPath()
                                        for (let n = 0; n < ring.length; n++) {
                                            let x = (ring[n][0] + 180) / 360 * width
                                            let y = (90 - ring[n][1]) / 180 * height
                                            if (n === 0) ctx.moveTo(x, y)
                                            else ctx.lineTo(x, y)
                                        }
                                        ctx.closePath(); ctx.fill()
                                    }
                                    ctx.fillStyle = root.blue
                                    ctx.strokeStyle = root.darkMode ? "#ffffff" : "#0b1735"
                                    ctx.lineWidth = 1
                                    for (let i = 0; i < points.length; i++) {
                                        let x = (points[i].longitude + 180) / 360 * width
                                        let y = (90 - points[i].latitude) / 180 * height
                                        ctx.beginPath(); ctx.arc(x, y, 4, 0, Math.PI * 2); ctx.fill(); ctx.stroke()
                                    }
                                }
                                Accessible.name: "Offline map of approximate locations for observed remote endpoints"
                            }
                            PlainLabel { text: "Base map: Natural Earth, public domain. Locations: " + (root.investigation.report.mapSource || "no offline data") + ". Approximate infrastructure locations, not a person's location. Private, reserved and unknown addresses remain unmapped."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { visible: networkMap.points.length === 0; text: "No mapped endpoints in this snapshot."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(160, contentHeight)
                                model: networkMap.points
                                clip: true
                                delegate: PlainLabel {
                                    required property var modelData
                                    width: ListView.view.width
                                    text: modelData.ip + " · " + modelData.label + " · " + Number(modelData.latitude).toFixed(2) + ", " + Number(modelData.longitude).toFixed(2)
                                    color: root.ink
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(360, Math.max(120, contentHeight))
                                model: root.scan.networkModel
                                clip: true
                                spacing: 8
                                delegate: Rectangle {
                                    id: netRow
                                    required property string protocol
                                    required property string kind
                                    required property string local
                                    required property string remote
                                    required property string state
                                    required property string pid
                                    required property string visibility
                                    width: ListView.view.width
                                    implicitHeight: networkDetails.implicitHeight + 24
                                    color: root.paper
                                    radius: 8
                                    border.color: root.stroke
                                    GridLayout {
                                        id: networkDetails
                                        columns: root.narrow ? 1 : 2
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        rowSpacing: 8
                                        columnSpacing: 12
                                        PlainLabel { text: netRow.protocol + " · " + netRow.kind + " · PID " + netRow.pid; color: root.ink; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        PlainLabel { text: netRow.state; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        PlainLabel { text: "Local: " + netRow.local; color: root.ink; font.family: "Cascadia Mono"; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: "Remote: " + netRow.remote; color: root.ink; font.family: "Cascadia Mono"; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                    }
                                }
                            }
                            PlainLabel { text: "Open ports alone are not threats. Socket observations do not expose HTTPS requests or payloads."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 4
                        ColumnLayout {
                            width: parent.width
                            spacing: 14
                            PlainLabel { text: "Quarantine and recovery"; color: root.ink; font.pixelSize: 22; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.response.status; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: "Vault contents use Windows user-bound encryption and restricted, non-executable objects. Keep this Windows account and its encryption keys available for restore. SQLite metadata remains unencrypted."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Button { text: "Refresh vault and journal"; enabled: !root.response.busy; onClicked: root.response.refresh() }
                            ProgressBar { visible: root.response.busy; indeterminate: true; Layout.fillWidth: true }
                            PlainLabel { visible: !root.response.entries.length; text: "No quarantine entries yet."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                model: root.response.entries
                                Layout.fillWidth: true
                                implicitHeight: Math.min(420, contentHeight)
                                clip: true
                                spacing: 10
                                delegate: Rectangle {
                                    id: vaultRow
                                    required property var modelData
                                    width: ListView.view.width
                                    implicitHeight: vaultContent.implicitHeight + 24
                                    color: root.paper
                                    radius: 8
                                    border.color: root.stroke
                                    ColumnLayout {
                                        id: vaultContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        PlainLabel { text: vaultRow.modelData.state + " · " + (vaultRow.modelData.path || ""); color: root.ink; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: vaultRow.modelData.sha256 || ""; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: vaultRow.modelData.detail || ""; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        Button { text: "Restore to new path…"; enabled: root.response.supported && !root.response.busy && (vaultRow.modelData.state === "stored" || vaultRow.modelData.state === "recovery_required"); onClicked: { if (root.response.selectAction(vaultRow.modelData.findingId, "restore")) responseDialog.open() } }
                                    }
                                }
                            }
                            PlainLabel { text: "Response journal · latest 200 actions"; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                model: root.response.journal
                                Layout.fillWidth: true
                                implicitHeight: Math.min(280, contentHeight)
                                clip: true
                                spacing: 10
                                delegate: PlainLabel {
                                    required property var modelData
                                    width: ListView.view.width
                                    text: modelData.action + " · " + modelData.state + " · " + modelData.updated + "\n" + modelData.detail
                                    color: root.muted
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 0 || root.currentPage === 2
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            PlainLabel { text: "Indicator checks"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.investigation.indicatorInfo; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: root.narrow ? 1 : 3
                                Button { text: "Windows registry"; Layout.fillWidth: true; enabled: root.storageReady && !root.investigation.busy && !root.scan.running; onClicked: root.investigation.scanRegistry() }
                                Button { text: "Browser artifacts"; Layout.fillWidth: true; enabled: root.storageReady && !root.investigation.busy && !root.scan.running; onClicked: root.investigation.scanBrowsers() }
                                Button { text: "Host / DNS / hosts"; Layout.fillWidth: true; enabled: root.storageReady && !root.investigation.busy && !root.scan.running; onClicked: root.investigation.scanHost() }
                                Button { text: "Research patterns"; Layout.fillWidth: true; enabled: root.storageReady && root.investigation.patternsAvailable && !!root.scan.selectedRoot && !root.investigation.busy && !root.scan.running && !root.response.busy; onClicked: root.investigation.scanPatterns(root.scan.selectedRoot) }
                            }
                            PlainLabel { text: "Registry checks inspect per-user COM and Run/RunOnce values in both registry views. Browser checks read metadata and bounded storage references from default profiles. No target is executed or contacted."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.investigation.patternsAvailable ? "Research patterns: select a folder or drive above. Two pinned Candiru rules inspect files up to 1 MiB, with a 256 MiB session limit. Matches require review; skipped files remain coverage gaps." : "Research pattern engine is not installed in this build."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Button { text: "Cancel indicator check"; visible: root.investigation.busy; onClicked: root.investigation.cancel() }
                            ProgressBar { visible: root.investigation.busy; indeterminate: true; Layout.fillWidth: true }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 5
                        ColumnLayout {
                            width: parent.width
                            spacing: 14
                            PlainLabel { text: "Saved scans"; color: root.ink; font.pixelSize: 22; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                            PlainLabel { text: "The schema separates file content, scan observations, findings, and user decisions. Repeated hashes are shown as seen before and still need current evidence before any verdict."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Button { text: "Refresh history"; onClicked: root.investigation.reloadHistory() }
                            PlainLabel { visible: !!root.investigation.contentHistory.sha256; text: "Content: " + (root.investigation.contentHistory.sha256 || "") + "\nFirst seen: " + (root.investigation.contentHistory.firstSeen || "") + "\nLast seen: " + (root.investigation.contentHistory.lastSeen || "") + " · " + (root.investigation.contentHistory.observations || 0) + " observations"; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                            ListView {
                                model: root.investigation.contentHistory.recent || []
                                Layout.fillWidth: true
                                implicitHeight: Math.min(300, contentHeight)
                                clip: true
                                spacing: 8
                                delegate: PlainLabel {
                                    required property var modelData
                                    width: ListView.view.width
                                    text: modelData.path + "\n" + modelData.observed + " · " + (modelData.verdict || "unclassified") + (modelData.ignored ? " · ignored" : "") + "\n" + (modelData.rule || "No finding recorded")
                                    color: root.muted
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            PlainLabel { visible: root.investigation.history.length === 0; text: "No saved scans yet."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(400, contentHeight)
                                model: root.investigation.history
                                clip: true
                                spacing: 8
                                delegate: Button {
                                    id: savedScan
                                    required property var modelData
                                    width: ListView.view.width
                                    implicitHeight: historyLabel.implicitHeight + 24
                                    enabled: !root.investigation.busy
                                    contentItem: PlainLabel {
                                        id: historyLabel
                                        text: savedScan.modelData.started + " · " + savedScan.modelData.state + " · " + savedScan.modelData.findings + " findings\n" + savedScan.modelData.configuration
                                        color: root.ink
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    onClicked: root.investigation.loadScan(modelData.id)
                                }
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 0 || root.currentPage === 2 || root.currentPage === 3 || root.currentPage === 5
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            PlainLabel { text: root.investigation.status; color: root.ink; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                            PlainLabel { text: "Selected report: " + (root.investigation.report.module || "none") + " · " + (root.investigation.report.state || ""); color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { visible: !!root.investigation.report.inventoryNote; text: root.investigation.report.inventoryNote || ""; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { visible: !!root.investigation.report.findingsLimited; text: "Finding preview/export is limited to 1,000; total saved: " + (root.investigation.report.totalFindings || 0); color: root.alert; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            Button { text: "Export report…"; enabled: !!root.investigation.report.id && !root.investigation.busy; onClicked: exportDialog.open() }
                            Button { visible: root.currentPage === 5; text: "Forget this scan's metadata…"; enabled: !!root.investigation.report.id && !root.investigation.busy && !root.scan.running && !root.response.busy; onClicked: forgetDialog.open() }
                            PlainLabel { text: "Indicator findings"; color: root.ink; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { visible: !(root.investigation.report.findings || []).length; text: "No findings in the selected report. Review coverage before interpreting this result."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(480, contentHeight)
                                model: root.investigation.report.findings || []
                                clip: true
                                spacing: 10
                                delegate: Rectangle {
                                    id: reportFinding
                                    required property var modelData
                                    width: ListView.view.width
                                    implicitHeight: reportContent.implicitHeight + 24
                                    radius: 8
                                    color: root.paper
                                    border.color: modelData.ignored ? root.stroke : root.alert
                                    ColumnLayout {
                                        id: reportContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        spacing: 8
                                        PlainLabel { text: (reportFinding.modelData.ignored ? "IGNORED · " : "") + reportFinding.modelData.indicator + " · " + reportFinding.modelData.evidence; color: root.ink; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        PlainLabel { text: "Source: " + reportFinding.modelData.source + " · Tier: " + reportFinding.modelData.tier; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere }
                                        TextArea { textFormat: TextEdit.PlainText; text: reportFinding.modelData.location || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; Layout.fillWidth: true; Accessible.name: "Finding location" }
                                        PlainLabel { text: reportFinding.modelData.explanation; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                                        Button { text: reportFinding.modelData.ignored ? "Undo ignore" : "Ignore this finding"; enabled: !!reportFinding.modelData.id && !root.investigation.busy; onClicked: root.investigation.setIgnored(reportFinding.modelData.id, !reportFinding.modelData.ignored) }
                                        Flow {
                                            visible: !!reportFinding.modelData.sha256
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Button { text: "Quarantine…"; enabled: root.response.supported && !root.response.busy && !root.scan.running; onClicked: { if (root.response.selectAction(reportFinding.modelData.id, "quarantine")) responseDialog.open() } }
                                            Button { text: "Delete permanently…"; enabled: root.response.supported && !root.response.busy && !root.scan.running; onClicked: { if (root.response.selectAction(reportFinding.modelData.id, "permanent_delete")) responseDialog.open() } }
                                        }
                                    }
                                }
                            }
                            PlainLabel { text: "Coverage and limits"; color: root.ink; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.response.status; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(320, contentHeight)
                                model: root.investigation.report.coverage || []
                                spacing: 10
                                clip: true
                                delegate: PlainLabel {
                                    required property var modelData
                                    width: ListView.view.width
                                    text: modelData.state.toUpperCase() + " · " + modelData.check + "\n" + modelData.reason
                                    color: root.muted
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            PlainLabel { visible: root.investigation.report.module === "registry" || root.investigation.report.module === "host"; text: "Observed registrations and file metadata · first 1,000"; color: root.ink; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            ListView {
                                Layout.fillWidth: true
                                implicitHeight: Math.min(320, contentHeight)
                                model: root.investigation.report.module === "registry" || root.investigation.report.module === "host" ? root.investigation.report.observations || [] : []
                                clip: true
                                spacing: 10
                                delegate: PlainLabel {
                                    required property var modelData
                                    readonly property var probe: modelData.targetEvidence || modelData
                                    width: ListView.view.width
                                    text: (modelData.location || modelData.path || "") + "\n" + (modelData.value || "") + "\n" + (probe.path || "") + "\n" + (probe.sha256 || "") + "\n" + (probe.signature || probe.problem || "")
                                    color: root.muted
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                        }
                    }

                    InfoPanel {
                        visible: root.currentPage === 6
                        ColumnLayout {
                            width: parent.width
                            spacing: 14
                            PlainLabel { text: "Local database"; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            PlainLabel { text: root.storageMessage; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                            TextArea { textFormat: TextEdit.PlainText;
                                text: root.storagePath
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.WrapAnywhere
                                Layout.fillWidth: true
                                Accessible.name: "Local SQLite database path"
                            }
                            PlainLabel { text: "SQLite metadata is not encrypted. Export or forget a selected scan in History; response journals are retained for recovery. Appearance is saved locally. No cloud sync or automatic scan runs."; color: root.muted; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        }
                    }

                    PlainLabel {
                        objectName: "footer"
                        text: "Known-indicator checks reduce uncertainty. A no-match result is not proof that a device is safe."
                        color: root.muted
                        font.pixelSize: 12
                        Layout.fillWidth: true
                        Layout.bottomMargin: 18
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
