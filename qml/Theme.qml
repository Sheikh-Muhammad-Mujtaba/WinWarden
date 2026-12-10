pragma Singleton
import QtQuick

QtObject {
    property bool dark: true
    property bool reducedMotion: false
    property bool compactDensity: false
    // Quiet investigation workspace: neutral evidence surfaces with teal reserved
    // for the current location, the primary action and keyboard focus.
    readonly property color background: dark ? "#0b1218" : "#f2f5f6"
    readonly property color surface: dark ? "#121c25" : "#ffffff"
    readonly property color sidebarSurface: dark ? "#0e1820" : "#ffffff"
    readonly property color surfaceRaised: dark ? "#182630" : "#e8eef0"
    readonly property color surfaceHover: dark ? "#20333d" : "#dce7e9"
    readonly property color border: dark ? "#2c414b" : "#b7c7cc"
    readonly property color borderStrong: dark ? "#6f8d98" : "#607983"
    readonly property color textPrimary: dark ? "#edf4f5" : "#14262d"
    readonly property color textSecondary: dark ? "#bed0d4" : "#36515a"
    readonly property color textMuted: dark ? "#9cb3b9" : "#49656e"
    readonly property color accent: dark ? "#52d6bc" : "#006b5f"
    readonly property color accentSoft: dark ? "#173b38" : "#d9f1eb"
    // Filled actions use a darker teal than focus and data accents so their
    // white labels remain readable in both themes.
    readonly property color primary: dark ? "#087a6c" : "#006b5f"
    readonly property color primaryHover: dark ? "#096b60" : "#005a50"
    readonly property color primaryPressed: dark ? "#075b52" : "#004940"
    readonly property color primaryContent: dark ? "#ffffff" : "#ffffff"
    readonly property color onAccent: dark ? "#092722" : "#f4fffc"
    readonly property color success: dark ? "#87dba7" : "#236641"
    readonly property color warning: dark ? "#edc47d" : "#795018"
    readonly property color danger: dark ? "#ffaaa6" : "#a32b35"
    readonly property color info: dark ? "#a8c9ee" : "#365f89"
    readonly property color transparent: "transparent"
    readonly property color overlay: dark ? "#b3101720" : "#993d5666"

    readonly property FontLoader bundledFont: FontLoader { source: "qrc:/ui/fonts/IBMPlexSans.ttf" }
    readonly property string sans: bundledFont.name || "Segoe UI"
    readonly property string monoFamily: "Consolas"
    readonly property int display: 30
    readonly property int stat: 26
    readonly property int title: 24
    readonly property int subtitle: 18
    readonly property int body: 14
    readonly property int label: 13
    readonly property int caption: 12
    readonly property int mono: 12
    readonly property int regular: Font.Normal
    readonly property int medium: Font.Medium
    readonly property int semibold: Font.DemiBold
    readonly property real lineHeight: 1.42
    readonly property int spacing4: 4
    readonly property int spacing8: 8
    readonly property int spacing12: 12
    readonly property int spacing16: 16
    readonly property int spacing20: 20
    readonly property int spacing24: 24
    readonly property int spacing32: 32
    readonly property int spacing48: 48
    readonly property int radiusSm: 6
    readonly property int radiusMd: 8
    readonly property int radiusLg: 12
    readonly property int hairline: 1
    readonly property int focusWidth: 2
    readonly property int fast: reducedMotion ? 0 : 120
    readonly property int base: reducedMotion ? 0 : 200
    readonly property int slow: reducedMotion ? 0 : 320
    readonly property int ease: Easing.OutCubic
    readonly property int tooltipDelay: 500
    readonly property int toastTime: 6000
    readonly property int iconSm: 16
    readonly property int icon: 20
    readonly property int iconLg: 24
    readonly property int buttonSm: 32
    readonly property int buttonMd: 40
    readonly property int buttonLg: 48
    readonly property int sidebar: 232
    readonly property int sidebarRail: 72
    // Collapse earlier so data pages keep a stable reading width on scaled displays.
    readonly property int sidebarCollapse: 1120
    readonly property int compact: 900
    readonly property int wide: 1400
    readonly property int contentMax: 1400
    // Density-aware layout tokens (Settings > Appearance): Comfortable / Compact.
    readonly property int titleBar: compactDensity ? 40 : 46
    readonly property int navRow: compactDensity ? 32 : 38
    readonly property int pagePadding: compactDensity ? spacing16 : spacing24
    readonly property int sectionGap: compactDensity ? spacing12 : spacing20
    readonly property int cardPadding: compactDensity ? spacing16 : spacing20
    readonly property int windowButton: 30
    readonly property int resizeBorder: 6
    readonly property int minWidth: 840
    readonly property int minHeight: 640
    readonly property int initialWidth: 1280
    readonly property int initialHeight: 840
    readonly property int statMin: 200
    readonly property int rowHeight: 56
    readonly property int tableHeight: 360
    readonly property int shortTableHeight: 240
    readonly property int detailWidth: 360
    readonly property int dialogWidth: 620
    readonly property int commandWidth: 560
    readonly property int popupHeight: 320
    readonly property int mapHeight: 280
    readonly property int progressHeight: 6
    readonly property real half: 0.5
    readonly property real scrollMinimum: 0.08
    readonly property real disabledOpacity: 0.65
    readonly property real iconStroke: 1.75
    readonly property int iconViewBox: 24
    readonly property int wideColumns: 3
    readonly property int compactColumns: 2
    readonly property int singleColumn: 1
    function semantic(kind) {
        return kind === "danger" || kind === "Critical" || kind === "High" ? danger
             : kind === "warning" || kind === "Medium" ? warning
             : kind === "success" || kind === "Low" ? success : info
    }
}
