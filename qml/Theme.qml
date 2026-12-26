pragma Singleton
import QtQuick

// Atlas design tokens (docs/DESIGN.md §4). Views never use literal colours,
// sizes or durations; they read them from here.
QtObject {
    id: theme

    // ---- modes (set from preferences at startup and by the user)
    property bool dark: false
    property bool touch: false
    property bool reducedMotion: false
    // Skins (Foxit model): Colourful tints the title bar with the theme colour.
    property bool colorful: true
    property int themeColor: 0
    // 0 is DerekSol, the publisher's own scheme and the default (dereksol.com:
    // near-black #0B1014 with red #ED2133 / #DE1D2E, grey text #A7AFB4).
    readonly property var themeColors: ["#0b1014", "#0b3d91", "#0a2f6e", "#0b4fae", "#155e75", "#6b3a6b", "#3c4148"]
    readonly property var themeColorNames: ["dereksol", "blue", "midnight", "sky", "teal", "plum", "graphite"]
    readonly property bool dereksol: themeColor === 0
    // Extra height for scripts with tall line boxes (0 since Nastaliq was dropped).
    property int scriptExtra: 0

    // Respect the Windows contrast palette even when an Atlas skin was selected.
    // Qt 6.10 reports the platform preference and palette changes live.
    property bool qaHighContrast: false // process-only visual QA; never persisted
    readonly property bool highContrast: qaHighContrast || Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
    readonly property SystemPalette contrastPalette: SystemPalette { colorGroup: SystemPalette.Active }

    // How much is left of a control that cannot be used now. Contrast themes have a
    // clear grey for it, so there it stays readable.
    readonly property real greyed: highContrast ? 0.66 : 0.38

    // ---- colour (§4.1). Neutral roles use Foxit's measured skin values
    // (FOXIT_PARITY §2); the accent is Atlas's own. Contrast in DESIGN.md.
    readonly property color canvas: highContrast ? contrastPalette.window : dark ? (dereksol ? "#0b1014" : "#242424") : "#f0f1f5"        // content background
    readonly property color panel: highContrast ? contrastPalette.window : dark ? (dereksol ? "#141b21" : "#333333") : "#fbfbfd"         // primary background
    readonly property color raised: highContrast ? contrastPalette.base : dark ? (dereksol ? "#1a2229" : "#333333") : "#ffffff"        // cards, fields, dialogs
    readonly property color sunken: highContrast ? contrastPalette.window : dark ? (dereksol ? "#0b1014" : "#333333") : "#f0f1f5"        // gap above tabs, tab strip
    readonly property color docTab: highContrast ? contrastPalette.window : dark ? (dereksol ? "#212a31" : "#424242") : "#f0f1f5"        // inactive document tab
    readonly property color ink: highContrast ? contrastPalette.windowText : dark ? "#e3e3e3" : "#131313"           // primary text
    readonly property color inkStrong: highContrast ? contrastPalette.windowText : dark ? "#f7f7f7" : "#333333"     // titles
    readonly property color muted: highContrast ? contrastPalette.windowText : dark ? (dereksol ? "#a7afb4" : "#bdbdbd") : "#515151"         // introductory text
    readonly property color line: highContrast ? contrastPalette.windowText : dark ? (dereksol ? "#212a31" : "#242424") : "#d8dbe5"          // tab and panel borders
    // The edge and separators of a menu, which can lie over any surface.
    readonly property color menuLine: highContrast ? contrastPalette.windowText : dark ? (dereksol ? "#3a464f" : "#5a5a5a") : "#d8dbe5"
    readonly property color spacing: highContrast ? contrastPalette.window : dark ? "#242424" : "#e6e9f0"       // ribbon and menu separators
    readonly property color controlBorder: highContrast ? contrastPalette.windowText : dark ? (dereksol ? "#6f787e" : "#7a7a7a") : "#9197a8" // inputs, check and radio
    readonly property color buttonBorder: highContrast ? contrastPalette.windowText : dark ? "#999999" : "#bcc1d1"
    // DerekSol red: #DE1D2E on white is 4.8:1; #FF6470 on the dark surfaces is 5:1 or more.
    readonly property color accent: highContrast ? contrastPalette.highlight
                                  : dereksol ? (dark ? "#ff6470" : "#de1d2e")
                                  : dark ? "#6cc4ff" : "#0b4fae"          // Atlas Blue / Sky (logo)
    readonly property color accentText: highContrast ? contrastPalette.highlightedText : dark ? "#131313" : "#ffffff"
    readonly property color accentSoft: highContrast ? contrastPalette.window
                                      : dereksol ? (dark ? "#3d1a20" : "#fde8ea")
                                      : dark ? "#123a66" : "#e3f1fb"
    // A selected row. A red accent's tint looks like an error, so that skin uses its gray.
    readonly property color selectedRow: dereksol && !highContrast ? pressed : accentSoft
    readonly property color hover: highContrast ? contrastPalette.window : dark ? (dereksol ? "#2a353d" : "#515151") : "#d8dbe5"
    readonly property color pressed: highContrast ? contrastPalette.window : dark ? (dereksol ? "#212a31" : "#424242") : "#e6e9f0"       // active / selected tool
    readonly property color danger: highContrast ? contrastPalette.windowText : dark ? "#f04439" : "#b3261e"
    readonly property color dangerSoft: highContrast ? contrastPalette.window : dark ? "#4a2525" : "#fff0ee"
    readonly property color dangerBorder: highContrast ? contrastPalette.windowText : "#e34036"
    readonly property color warning: highContrast ? contrastPalette.windowText : dark ? "#efc27e" : "#87550b"
    readonly property color warningSoft: highContrast ? contrastPalette.window : dark ? "#3b3330" : "#f6ecdc"
    // The colours Qt's own controls take. A window gets them all at once, through whole():
    // set one by one, each colour went through every control and menu of the window, which
    // was a fifth of the time Atlas took to start.
    readonly property Palette windowPalette: Palette {
        window: theme.canvas; windowText: theme.ink; base: theme.raised; alternateBase: theme.panel; text: theme.ink
        button: theme.raised; buttonText: theme.ink; highlight: theme.accent; highlightedText: theme.accentText
        placeholderText: theme.muted; toolTipBase: theme.raised; toolTipText: theme.ink
        mid: theme.line; dark: theme.controlBorder; light: theme.panel
    }
    readonly property Palette dialogPalette: Palette {
        window: theme.raised; windowText: theme.ink; base: theme.raised; text: theme.ink
        button: theme.raised; buttonText: theme.ink; highlight: theme.accent; highlightedText: theme.accentText
        placeholderText: theme.muted; toolTipBase: theme.raised; toolTipText: theme.ink
    }
    function whole(colors) {
        void colors.window // read here, so that a new theme reaches the window
        return colors
    }
    // Workspace chrome (FOXIT_PARITY §1).
    readonly property color chrome: panel                               // title area, ribbon, status bar
    readonly property color rail: highContrast ? contrastPalette.window : dark ? (dereksol ? "#11181d" : "#424242") : "#f5f6fa"          // nav rail, File page list
    readonly property color chromeLine: highContrast ? contrastPalette.windowText : dark ? (dereksol ? "#040709" : "#131313") : "#c7ccd9"    // frame borders
    readonly property bool titleBarTinted: colorful && !dark && !highContrast
    readonly property color titleBar: titleBarTinted ? themeColors[themeColor] : panel
    readonly property color titleBarText: titleBarTinted ? "#ffffff" : ink
    // 1 px outline of the frameless window. On a tinted title bar it takes the
    // title bar's colour: the light frame line read as a white edge around the window.
    readonly property color windowFrame: titleBarTinted ? Qt.darker(titleBar, 1.2) : highContrast ? chromeLine : dark ? "#131313" : "#8d93a3"
    readonly property color titleBarHover: titleBarTinted ? Qt.rgba(1, 1, 1, 0.16) : hover
    readonly property color closeHover: highContrast ? contrastPalette.highlight : "#c42b1c"   // Windows caption close colour
    readonly property color closeHoverText: highContrast ? contrastPalette.highlightedText : "#ffffff"
    readonly property color brand: highContrast ? contrastPalette.windowText : dark ? accent : themeColors[themeColor]
    readonly property color readerBackdrop: canvas
    // Black or white like the Windows ring: in the red skin an accent ring read as an error.
    readonly property color focusRing: highContrast ? contrastPalette.highlight : ink
    // A field shows its caret, so its own line only darkens.
    readonly property int fieldFocusLine: highContrast ? 2 : 1
    readonly property color readingShade: "#73000000" // around the strip of the reading ruler
    readonly property color pageShadow: highContrast ? "transparent" : dark ? "#66000000" : "#26000000"

    readonly property color themeColorTick: "#ffffff" // on every theme colour, all of them dark

    // Reading colours (rendering only, never written to the PDF).
    property int readingColors: 0
    property color ownPaper: "#ffffff" // the reader's own pair
    property color ownInk: "#000000"
    property bool contrastPages: true  // pages follow a Windows contrast theme
    readonly property bool followsContrast: highContrast && contrastPages
    // What pages are drawn in: under a contrast theme its pair, in place of the reader's own.
    readonly property int pageColors: followsContrast ? 5 : readingColors
    readonly property color pagePaper: followsContrast ? contrastPalette.base : ownPaper
    readonly property color pageInk: followsContrast ? contrastPalette.text : ownInk
    readonly property var readingPaper: ["#ffffff", "#f4ecd8", "#1b1b1d", "#000000", "#cce8cf", pagePaper, "#000000", "#ffffff"]
    readonly property var readingChoices: [0, 1, 4, 2, 6, 3, 7, 5] // in the order they are offered
    // The frame of what is chosen on a page in each of these: at least 3:1 on its paper.
    readonly property var pageSelection: highContrast ? readingPaper.map(() => accent)
        : ["#0b4fae", "#0b4fae", "#7ab0ff", "#7ab0ff", "#0b4fae", 0.299 * pagePaper.r + 0.587 * pagePaper.g + 0.114 * pagePaper.b < 0.5 ? "#7ab0ff" : "#0b4fae", "#7ab0ff", "#0b4fae"]

    // A colour a PDF gives to words Atlas writes on its own background, such as a bookmark's
    // title: as it is where it can be read, else nearer to the ink until it can (WCAG 4.5).
    function readable(color, background) {
        if (highContrast) return ink
        const part = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        const light = c => 0.2126 * part(c.r) + 0.7152 * part(c.g) + 0.0722 * part(c.b)
        const behind = light(background)
        const enough = c => (Math.max(light(c), behind) + 0.05) / (Math.min(light(c), behind) + 0.05) >= 4.5
        for (let mix = 0; mix < 1; mix += 0.1) {
            const c = Qt.rgba(color.r + (ink.r - color.r) * mix, color.g + (ink.g - color.g) * mix, color.b + (ink.b - color.b) * mix, 1)
            if (enough(c)) return c
        }
        return ink
    }

    // ---- spacing (§4.3, 4 px grid)
    readonly property int xs: 4
    readonly property int sm: 8
    readonly property int md: 12
    readonly property int lg: 16
    readonly property int xl: 24
    readonly property int xxl: 32

    // ---- type (§4.2). Pixel sizes on the one scale; nothing is smaller than caption.
    readonly property int fontDisplay: 28
    readonly property int fontTitle: 20
    readonly property int fontHeading: 16
    readonly property int fontBody: 14
    readonly property int fontCaption: 12
    readonly property int fontMenu: 12 // as Foxit; Arabic and Urdu one pixel more

    // ---- shape
    // Foxit's corners, measured: tools, rows and fields 2, buttons and menus 4. Windows 11 dialogs 8.
    readonly property int radiusSmall: 2
    readonly property int radiusControl: 4
    readonly property int radiusSurface: 8

    // Desktop menus retain shaped text height; touch mode keeps larger targets.
    readonly property int libraryCoverHeight: 108
    readonly property int menuRowMinimum: touch ? 40 : 24 // Foxit 23 px, WCAG 2.2 target 24 px
    readonly property int menuMinimumWidth: 180
    readonly property int menuGutter: 28 // the icon and check mark column
    readonly property int menuMaximumWidth: 480

    // ---- sizes
    readonly property int scrollBar: touch ? 16 : 12
    readonly property int scrollThumbMinimum: touch ? 48 : 28 // a long book still has a thumb to take hold of
    readonly property int controlHeight: (touch ? 40 : 32) + scriptExtra
    readonly property int dialogControlHeight: (touch ? 40 : 26) + scriptExtra // in windows, as Foxit
    readonly property int dialogButtonWidth: 86
    readonly property int iconButton: touch ? 40 : 32
    readonly property int iconSize: touch ? 20 : 18
    readonly property int toolButton: touch ? 40 : 26 // in panels, the find bar and the status bar
    readonly property int splitter: touch ? 16 : 10
    readonly property int tipDelay: 600
    readonly property int spinnerDelay: 400
    readonly property int titleBarHeight: (touch ? 56 : 48)
    readonly property int qatButton: touch ? 40 : 32
    readonly property int captionButton: 46
    readonly property int ribbonTabHeight: (touch ? 36 : 28) + scriptExtra
    readonly property int ribbonHeight: (touch ? 80 : 72) + scriptExtra
    readonly property int docTabWidth: 124
    readonly property int docTabWidest: 360
    readonly property int railWidth: touch ? 48 : 40
    readonly property int backstageListWidth: 210
    readonly property int tabBarHeight: (touch ? 36 : 28) + scriptExtra
    readonly property int commandBarHeight: (touch ? 48 : 40) + scriptExtra
    readonly property int statusBarHeight: (touch ? 40 : 32) + scriptExtra

    // ---- marks on a button or a row. Fills say nothing in a contrast theme, so a
    // line shows what is under the mouse (1) and what is chosen (2).
    function markWidth(focused, chosen, hovered) {
        return focused ? 2 : !highContrast ? 0 : chosen ? 2 : hovered ? 1 : 0
    }
    function markColor(focused) { return focused ? focusRing : ink }

    // ---- motion
    readonly property int fast: reducedMotion ? 0 : 120
    readonly property int normal: reducedMotion ? 0 : 180

    // ---- icons (assets/icons, Fluent UI System Icons, MIT)
    function icon(name) {
        return Qt.resolvedUrl("assets/icons/" + name + ".svg")
    }
    // The ones that turn round in Arabic and Urdu, as the icon set itself says; not the turning
    // arrows, since clockwise is the same in every language. A panel stands on the other side.
    readonly property var turningIcons: ["arrow_export", "arrow_import", "arrow_left", "arrow_right", "arrow_next", "arrow_previous",
        "arrow_redo", "arrow_reply", "arrow_undo", "comment", "comment_multiple", "folder_open", "panel_left", "send",
        "text_indent_decrease", "text_indent_increase"]
    function turnsRound(name) { return turningIcons.indexOf(name) >= 0 }
}
