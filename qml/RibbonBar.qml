import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import Atlas.Reader

// Foxit-style ribbon (FOXIT_PARITY §1, §3): a 28 px tab row (File + task
// tabs) over a 72 px command area of grouped buttons. Tabs appear only when
// their commands work; commands that need a document are disabled in the
// Library. Ctrl+F11 or the chevron collapses the command area.
Rectangle {
    id: ribbon

    property var viewport: null          // active ReaderViewport or null
    property int currentTab: 1           // 0 File, 1 Home, 2 Edit, 3 Comment, 4 View, 5 Accessibility, 6 Help
    property var hub: null                // the open book's DocumentComments or null
    readonly property bool canComment: hub !== null && hub.annotations.canEdit
    property bool backstageOpen: false
    property int shapeTool: ReaderViewport.RectangleTool // what the picture of Drawing draws: the last one chosen
    property bool peek: false            // collapsed ribbon shown temporarily
    readonly property bool hasDocument: viewport !== null
    property bool reading: false         // Read Mode: the row of tabs alone, and a tab opens over the page
    onReadingChanged: peek = false
    readonly property bool collapsed: preferences.ribbonCollapsed || reading
    // Keeping the commands open ends Read Mode, which is there to put them away.
    function togglePinned() {
        preferences.ribbonCollapsed = !collapsed
        AppState.readMode = false
        peek = false
    }
    readonly property bool showCommands: !collapsed || peek

    signal fileRequested()
    signal aboutRequested()
    signal shortcutsRequested()
    signal checkUpdatesRequested()
    signal preferencesRequested(string page)
    signal findRequested()
    signal bookmarkRequested()
    signal autoBookmarksRequested()
    signal searchRequested()
    signal zoomToRequested()
    signal flattenRequested()
    signal wordCountRequested()

    function setTool(tool) { if (viewport) viewport.tool = tool }

    // Collapsed, it keeps its row of tabs; what a tab shows for a moment lies over the page.
    readonly property int dockedHeight: Theme.ribbonTabHeight + (collapsed || backstageOpen ? 1 : Theme.ribbonHeight + 5)
    implicitHeight: Theme.ribbonTabHeight + (showCommands && !backstageOpen ? Theme.ribbonHeight + 5 : 1)
    color: Theme.chrome

    readonly property var tabs: [
        { key: "ribbon.file" }, { key: "ribbon.home" }, { key: "ribbon.edit" }, { key: "ribbon.comment" },
        { key: "ribbon.view" }, { key: "ribbon.accessibility" }, { key: "ribbon.help" }
    ]

    function zoomTo(factor) { if (viewport) viewport.zoom = factor }

    // Left and Right go from button to button in the same row, as in every ribbon.
    function along(row, event, right) {
        const from = Window.activeFocusItem
        const next = from ? from.nextItemInFocusChain(right !== I18n.rtl) : null
        for (let up = next; up; up = up.parent) if (up === row) { next.forceActiveFocus(right !== I18n.rtl ? Qt.TabFocusReason : Qt.BacktabFocusReason); return }
        event.accepted = from !== null // at the end it stays there
    }
    // Tab passes a row in one step; the arrows go through it.
    readonly property Item keyboardAt: Window.activeFocusItem
    function isIn(row, item) { for (let up = item; up; up = up.parent) if (up === row) return true; return false }
    function leaveRow(forward) {
        const row = isIn(commands, keyboardAt) ? commands : tabRow
        if (row === commands && !forward) { firstStop().forceActiveFocus(Qt.BacktabFocusReason); return }
        let next = keyboardAt
        for (let n = 0; n < 200 && next && isIn(row, next); ++n) next = next.nextItemInFocusChain(forward)
        if (next) next.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    function firstStop() { return tabButtons.itemAt(backstageOpen ? 0 : currentTab) }
    Shortcut { sequence: "Tab"; enabled: atlasAccessibility.keyboardWindow === ribbon.Window.window && (ribbon.isIn(tabRow, ribbon.keyboardAt) || ribbon.isIn(commands, ribbon.keyboardAt)); onActivated: ribbon.leaveRow(true) }
    Shortcut { sequence: "Shift+Tab"; enabled: atlasAccessibility.keyboardWindow === ribbon.Window.window && (ribbon.isIn(tabRow, ribbon.keyboardAt) || ribbon.isIn(commands, ribbon.keyboardAt)); onActivated: ribbon.leaveRow(false) }

    // A collapsed ribbon that was opened for one command closes when it has run (Office).
    signal pageRequested()
    function commandRun() {
        if (!peek) return
        const byKey = isIn(commands, keyboardAt)
        peek = false
        if (byKey) pageRequested()
    }

    // ---- tab row
    Row {
        id: tabRow
        Keys.onLeftPressed: event => ribbon.along(tabRow, event, false)
        Keys.onRightPressed: event => ribbon.along(tabRow, event, true)
        height: Theme.ribbonTabHeight
        anchors.left: parent.left
        anchors.leftMargin: 0
        Repeater {
            id: tabButtons
            model: ribbon.tabs
            delegate: AbstractButton {
                id: tabButton
                required property int index
                required property var modelData
                readonly property bool selected: index === 0 ? ribbon.backstageOpen
                    : !ribbon.backstageOpen && ribbon.showCommands && ribbon.currentTab === index
                height: Theme.ribbonTabHeight
                width: label.implicitWidth + 32
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Accessible.role: Accessible.PageTab
                Accessible.name: label.text
                Accessible.selected: selected
                onClicked: {
                    if (index === 0) { ribbon.fileRequested(); return }
                    if (ribbon.collapsed) ribbon.peek = !(ribbon.peek && ribbon.currentTab === index)
                    ribbon.currentTab = index
                }
                onDoubleClicked: if (index > 0) ribbon.togglePinned()
                background: Rectangle {
                    color: tabButton.down ? Theme.pressed : tabButton.hovered && !tabButton.selected ? Theme.hover : "transparent"
                    border.width: Theme.markWidth(tabButton.visualFocus, false, tabButton.hovered)
                    border.color: Theme.markColor(tabButton.visualFocus)
                }
                contentItem: Item {
                    Text {
                        id: label
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -1
                        text: I18n.t(tabButton.modelData.key)
                        font.family: I18n.uiFamily
                        font.pixelSize: Theme.fontBody
                        font.weight: tabButton.selected ? Font.DemiBold : Font.Normal
                        color: tabButton.selected ? Theme.brand : Theme.muted
                    }
                    Rectangle { // 3 px underline the width of the text (Foxit)
                        visible: tabButton.selected
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 4
                        width: label.implicitWidth
                        height: 3
                        color: Theme.brand
                    }
                }
            }
        }
    }

    // ---- command area
    Item {
        id: commands
        visible: ribbon.showCommands && !ribbon.backstageOpen
        anchors.top: tabRow.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.ribbonHeight
        Keys.onLeftPressed: event => ribbon.along(commands, event, false)
        Keys.onRightPressed: event => ribbon.along(commands, event, true)
        MouseArea { // over the page, a click between the buttons must not reach it
            anchors.fill: parent
            enabled: ribbon.peek
            acceptedButtons: Qt.AllButtons
            onWheel: {}
        }

        component Separator: Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            color: Theme.spacing
        }

        RibbonStrip {
            id: strip
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom; rightMargin: 32 } // beside the chevron
            current: ribbon.currentTab - 1
            rtl: I18n.rtl

            // Home
            RowLayout {
                visible: ribbon.currentTab === 1
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2
                RibbonButton {
                    iconName: "hand_left"
                    text: I18n.t("cmd.hand")
                    help: I18n.t("help.hand")
                    shortcutHint: "Alt+3"
                    choice: true
                    on: !ribbon.hasDocument || ribbon.viewport.tool === ReaderViewport.HandTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.HandTool)
                }
                RibbonButton {
                    iconName: "cursor"
                    text: I18n.t("cmd.selectText")
                    help: I18n.t("help.selectText")
                    shortcutHint: "Alt+6"
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === ReaderViewport.SelectTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.SelectTool)
                }
                RibbonButton {
                    iconName: "screenshot"
                    text: I18n.t("cmd.snapshot")
                    help: I18n.t("help.snapshot")
                    shortcutHint: "Alt+7"
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === ReaderViewport.SnapshotTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.SnapshotTool)
                }
                RibbonButton {
                    iconName: "clipboard"
                    text: I18n.t("cmd.clipboard")
                    help: I18n.t("help.clipboard")
                    enabled: ribbon.hasDocument
                    menu: clipboardMenu
                }
                RibbonButton {
                    iconName: "bookmark"
                    text: I18n.t("cmd.bookmark")
                    help: I18n.t("help.bookmark")
                    shortcutHint: "Ctrl+B"
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.bookmarkRequested()
                }
                Separator {}
                RibbonButton {
                    iconName: "zoom_in"
                    text: I18n.t("cmd.zoom")
                    enabled: ribbon.hasDocument
                    menu: zoomMenu
                    split: true
                    help: I18n.t("help.zoomIn")
                    helpTitle: I18n.t("zoom.in")
                    helpKeys: "Ctrl++"
                    onRun: ribbon.viewport.zoomStep(1)
                }
                RibbonButton {
                    iconName: "page_fit"
                    text: I18n.t("cmd.pageFit")
                    enabled: ribbon.hasDocument
                    menu: fitMenu
                    split: true
                    help: I18n.t("help.fitPage")
                    helpTitle: I18n.t("zoom.fitPage")
                    helpKeys: "Ctrl+0"
                    onRun: ribbon.viewport.fitMode = ReaderViewport.Page
                }
                RibbonButton {
                    iconName: "arrow_rotate_clockwise"
                    text: I18n.t("cmd.rotateView")
                    enabled: ribbon.hasDocument
                    menu: rotateMenu
                    split: true
                    help: I18n.t("help.rotateClockwise")
                    helpTitle: I18n.t("cmd.rotateClockwise")
                    helpKeys: "Ctrl+Shift++"
                    onRun: ribbon.viewport.rotateView(1)
                }
                Separator {}
                RibbonButton {
                    iconName: "search"
                    text: I18n.t("find.title")
                    help: I18n.t("help.find")
                    shortcutHint: "Ctrl+F"
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.findRequested()
                }
                RibbonButton {
                    iconName: "search_square"
                    text: I18n.t("panel.search")
                    help: I18n.t("help.search")
                    shortcutHint: "Ctrl+Shift+F"
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.searchRequested()
                }
                Separator { visible: ribbon.width >= 960 }
                Repeater {   // Foxit has these on Home too; a narrow window finds them on Comment
                    model: [ReaderViewport.SelectAnnotationTool, ReaderViewport.TypewriterTool, ReaderViewport.HighlightTool]
                    delegate: RibbonButton {
                        required property int modelData
                        readonly property var entry: CommentTools.entry(modelData)
                        visible: ribbon.width >= 960
                        iconName: entry.icon
                        text: I18n.t(entry.key)
                        help: I18n.t("help." + entry.key)
                        shortcutHint: entry.keys
                        enabled: ribbon.canComment
                        choice: true
                        on: ribbon.hasDocument && ribbon.viewport.tool === modelData
                        onClicked: ribbon.hub.useTool(modelData)
                    }
                }
            }

            // Edit (Foxit: Hand, Select | Content | Add | Links: …, Bookmark, Auto Create
            // Bookmarks | Insert). Only the commands Atlas can do today are shown.
            RowLayout {
                visible: ribbon.currentTab === 2
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2
                RibbonButton {
                    iconName: "hand_left"
                    text: I18n.t("cmd.hand")
                    help: I18n.t("help.hand")
                    shortcutHint: "Alt+3"
                    choice: true
                    on: !ribbon.hasDocument || ribbon.viewport.tool === ReaderViewport.HandTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.HandTool)
                }
                RibbonButton {
                    iconName: "cursor"
                    text: I18n.t("cmd.selectText")
                    help: I18n.t("help.selectText")
                    shortcutHint: "Alt+6"
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === ReaderViewport.SelectTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.SelectTool)
                }
                Separator {}
                RibbonButton {
                    iconName: "bookmark"
                    text: I18n.t("cmd.bookmark")
                    help: I18n.t("help.bookmark")
                    shortcutHint: "Ctrl+B"
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.bookmarkRequested()
                }
                RibbonButton {
                    iconName: "text_bullet_list_tree"
                    text: I18n.t("cmd.autoBookmarks")
                    help: I18n.t("help.autoBookmarks")
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.autoBookmarksRequested()
                }
            }

            // Comment (Foxit: Hand, Select | Text Markup | Pin | Typewriter | Drawing | Manage Comments)
            RowLayout {
                visible: ribbon.currentTab === 3
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2

                component ToolButton: RibbonButton {
                    required property int tool
                    readonly property var entry: CommentTools.entry(tool)
                    iconName: entry.icon
                    text: I18n.t(entry.key)
                    help: I18n.t("help." + entry.key)
                    shortcutHint: entry.keys
                    enabled: ribbon.canComment
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === tool
                    onClicked: ribbon.hub.useTool(tool)
                }
                component SmallToolButton: RibbonSmallButton {
                    required property int tool
                    readonly property var entry: CommentTools.entry(tool)
                    iconName: entry.icon
                    text: I18n.t(entry.key)
                    help: I18n.t("help." + entry.key)
                    shortcutHint: entry.keys
                    enabled: ribbon.canComment
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === tool
                    onClicked: ribbon.hub.useTool(tool)
                }

                // Both are on the Home tab too: a narrow window leaves them out here.
                RibbonButton {
                    visible: ribbon.width >= 960
                    iconName: "hand_left"
                    text: I18n.t("cmd.hand")
                    help: I18n.t("help.hand")
                    shortcutHint: "Alt+3"
                    choice: true
                    on: !ribbon.hasDocument || ribbon.viewport.tool === ReaderViewport.HandTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.HandTool)
                }
                RibbonButton {
                    visible: ribbon.width >= 960
                    iconName: "cursor"
                    text: I18n.t("cmd.selectText")
                    help: I18n.t("help.selectText")
                    shortcutHint: "Alt+6"
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.tool === ReaderViewport.SelectTool
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.setTool(ReaderViewport.SelectTool)
                }
                Separator { visible: ribbon.width >= 960 }
                ToolButton { tool: ReaderViewport.HighlightTool; swatch: preferences.toolStyles.highlight.color }
                Grid {
                    Layout.alignment: Qt.AlignVCenter
                    rows: 2
                    flow: Grid.TopToBottom
                    spacing: 4
                    SmallToolButton { tool: ReaderViewport.UnderlineTool }
                    SmallToolButton { tool: ReaderViewport.StrikeoutTool }
                    SmallToolButton { tool: ReaderViewport.SquigglyTool }
                    SmallToolButton { tool: ReaderViewport.AreaHighlightTool }
                    SmallToolButton { tool: ReaderViewport.ReplaceTextTool }
                    SmallToolButton { tool: ReaderViewport.InsertTextTool }
                    RibbonSmallButton {
                        iconName: "search_square"
                        text: I18n.t("comments.searchHighlight")
                        help: I18n.t("help.searchHighlight")
                        enabled: ribbon.canComment
                        onClicked: ribbon.searchRequested()
                    }
                }
                Separator {}
                ToolButton { tool: ReaderViewport.NoteTool }
                Grid {
                    Layout.alignment: Qt.AlignVCenter
                    rows: 2
                    flow: Grid.TopToBottom
                    spacing: 4
                    SmallToolButton { tool: ReaderViewport.TypewriterTool }
                    SmallToolButton { tool: ReaderViewport.TextboxTool }
                    SmallToolButton { tool: ReaderViewport.CalloutTool }
                }
                Separator {}
                ToolButton { tool: ReaderViewport.PencilTool; swatch: preferences.toolStyles.pencil.color }
                ToolButton { tool: ReaderViewport.MarkerTool; swatch: preferences.toolStyles.marker.color }
                ToolButton { tool: ReaderViewport.EraserTool }
                RibbonButton {
                    readonly property var entry: CommentTools.entry(ribbon.shapeTool)
                    iconName: entry.icon
                    text: I18n.t("comment.drawing")
                    enabled: ribbon.canComment
                    on: ribbon.hasDocument && ribbon.viewport.tool === ribbon.shapeTool
                    menu: shapesMenu
                    split: true
                    help: I18n.t("help." + entry.key)
                    helpTitle: I18n.t(entry.key)
                    onRun: ribbon.hub.useTool(ribbon.shapeTool)
                }
                Grid {
                    Layout.alignment: Qt.AlignVCenter
                    rows: 2
                    flow: Grid.TopToBottom
                    spacing: 4
                    SmallToolButton { tool: ReaderViewport.SelectAnnotationTool }
                    SmallToolButton { tool: ReaderViewport.LassoTool }
                }
                Separator {}
                RibbonButton {
                    iconName: "comment_multiple"
                    text: I18n.t("comments.manage")
                    help: I18n.t("help.manage")
                    enabled: ribbon.hub !== null
                    menu: manageMenu
                }
                RibbonButton {
                    iconName: "arrow_export"
                    text: I18n.t("comments.exportShort")
                    help: I18n.t("help.export")
                    enabled: ribbon.hub !== null && ribbon.hub.comments.total > 0
                    menu: exportMenu
                }
            }

            // View
            RowLayout {
                visible: ribbon.currentTab === 4
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2
                RibbonButton {
                    iconName: "book_open"
                    text: I18n.t("cmd.readMode")
                    help: I18n.t("help.readMode")
                    shortcutHint: "Ctrl+H"
                    enabled: ribbon.hasDocument
                    choice: true
                    on: AppState.readMode
                    onClicked: AppState.readMode = !AppState.readMode
                }
                RibbonButton {
                    iconName: "full_screen_maximize"
                    text: I18n.t("cmd.fullScreen")
                    help: I18n.t("help.fullScreen")
                    shortcutHint: "F11"
                    choice: true
                    on: AppState.fullScreen
                    onClicked: AppState.fullScreen = !AppState.fullScreen
                }
                RibbonButton {
                    iconName: "arrow_bidirectional_left_right"
                    text: I18n.t("cmd.reverseView")
                    help: I18n.t("help.reverseView")
                    enabled: ribbon.hasDocument
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.rightToLeft
                    onClicked: ribbon.viewport.rightToLeft = !ribbon.viewport.rightToLeft
                }
                RibbonButton {
                    iconName: "color"
                    text: I18n.t("cmd.visualMode")
                    help: I18n.t("help.visualMode")
                    menu: colorsMenu
                }
                Separator {}
                // Page Display (Foxit: small buttons, two rows)
                Grid {
                    Layout.alignment: Qt.AlignVCenter
                    rows: 2
                    flow: Grid.TopToBottom
                    spacing: 4
                    Repeater {
                        model: [
                            { icon: "document_one_page", key: "cmd.singlePage", mode: 0 },
                            { icon: "document_page_break", key: "cmd.continuous", mode: 1 },
                            { icon: "book", key: "cmd.facing", mode: 2 },
                            { icon: "document_landscape_split", key: "cmd.continuousFacing", mode: 3 }
                        ]
                        delegate: RibbonSmallButton {
                            required property var modelData
                            iconName: modelData.icon
                            text: I18n.t(modelData.key)
                            help: I18n.t("help." + modelData.key)
                            enabled: ribbon.hasDocument
                            choice: true
                            on: ribbon.hasDocument && ribbon.viewport.pageDisplay === modelData.mode
                            onClicked: ribbon.viewport.pageDisplay = modelData.mode
                        }
                    }
                    RibbonSmallButton {
                        iconName: "book_open"
                        text: I18n.t("cmd.coverPage")
                        help: I18n.t("help.coverPage")
                        enabled: ribbon.hasDocument && ribbon.viewport.pageDisplay >= 2
                        choice: true
                        on: ribbon.hasDocument && ribbon.viewport.coverPage
                        onClicked: ribbon.viewport.coverPage = !ribbon.viewport.coverPage
                    }
                }
                Separator {}
                RibbonButton {
                    iconName: "arrow_rotate_clockwise"
                    text: I18n.t("cmd.rotateView")
                    enabled: ribbon.hasDocument
                    menu: rotateMenu
                    split: true
                    help: I18n.t("help.rotateClockwise")
                    helpTitle: I18n.t("cmd.rotateClockwise")
                    helpKeys: "Ctrl+Shift++"
                    onRun: ribbon.viewport.rotateView(1)
                }
                Separator {}
                RibbonButton {
                    iconName: "arrow_autofit_down"
                    text: I18n.t("cmd.autoScroll")
                    help: I18n.t("help.autoScroll")
                    shortcutHint: "Ctrl+Shift+H"
                    enabled: ribbon.hasDocument
                    choice: true
                    on: ribbon.hasDocument && ribbon.viewport.autoScrolling
                    onClicked: ribbon.viewport.toggleAutoScroll()
                }
                RibbonButton {
                    iconName: "text_word_count"
                    text: I18n.t("wordCount.title")
                    help: I18n.t("help.wordCount")
                    enabled: ribbon.hasDocument
                    onClicked: ribbon.wordCountRequested()
                }
                Separator {}
                RibbonButton {
                    iconName: "settings"
                    text: I18n.t("cmd.viewSetting")
                    help: I18n.t("help.viewSetting")
                    menu: viewSettingMenu
                }
            }

            // Accessibility
            RowLayout {
                visible: ribbon.currentTab === 5
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2
                RibbonButton {
                    iconName: "accessibility"
                    text: I18n.t("cmd.readingOption")
                    help: I18n.t("help.readingOption")
                    onClicked: ribbon.preferencesRequested("accessibility")
                }
                RibbonButton {
                    iconName: "ruler"
                    text: I18n.t("cmd.readingRuler")
                    help: I18n.t("help.readingRuler")
                    choice: true
                    on: preferences.readingRuler
                    onClicked: preferences.readingRuler = !preferences.readingRuler
                }
                RibbonButton {
                    iconName: "tablet"
                    text: I18n.t("cmd.touchMode")
                    help: I18n.t("help.touchMode")
                    choice: true
                    on: preferences.touchMode
                    onClicked: preferences.touchMode = !preferences.touchMode
                }
            }

            // Help
            RowLayout {
                visible: ribbon.currentTab === 6
                anchors.left: parent.left
                anchors.leftMargin: 4
                height: parent.height
                spacing: 2
                RibbonButton {
                    iconName: "info"
                    text: I18n.t("cmd.about")
                    help: I18n.t("help.about")
                    onClicked: ribbon.aboutRequested()
                }
                RibbonButton {
                    iconName: "arrow_sync"
                    text: I18n.t("updates.check")
                    help: I18n.t("help.checkUpdates")
                    onClicked: ribbon.checkUpdatesRequested()
                }
                RibbonButton {
                    iconName: "keyboard"
                    text: I18n.t("shortcuts.title")
                    help: I18n.t("help.shortcuts")
                    onClicked: ribbon.shortcutsRequested()
                }
                RibbonButton {
                    iconName: "open"
                    text: I18n.t("cmd.dereksol")
                    help: I18n.t("help.dereksol")
                    onClicked: readerController.openExternalLink("https://dereksol.com")
                }
            }
        }

        AtlasIconButton {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 4
            implicitWidth: Theme.touch ? Theme.toolButton : 24
            implicitHeight: implicitWidth
            iconSize: 14
            iconName: ribbon.collapsed ? "pin" : "chevron_up"
            text: ribbon.collapsed ? I18n.t("ribbon.pin") : I18n.t("ribbon.collapse")
            help: ribbon.collapsed ? I18n.t("help.ribbonPin") : I18n.t("help.ribbonCollapse")
            shortcutHint: "Ctrl+F11"
            onClicked: ribbon.togglePinned()
        }
    }

    // bottom line (Foxit: 4 px padding then a 1 px line)
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.chromeLine }

    // ---- menus
    // Visual QA (--show menu:<name>)
    function menuQa(name) {
        const menus = { clipboard: clipboardMenu, zoom: zoomMenu, fit: fitMenu, rotate: rotateMenu, colors: colorsMenu, view: viewSettingMenu,
                        shapes: shapesMenu, manage: manageMenu, export: exportMenu }
        if (menus[name]) menus[name].popup(ribbon, ribbon.width / 3, ribbon.height)
    }
    // Visual QA (--show help:<x>,<y>)
    function helpQa(x, y) { helpCard.target = helpCard.buttonAt(x, y) }
    readonly property alias card: helpCard
    HelpCard { id: helpCard; bar: ribbon }
    AtlasMenu {
        id: clipboardMenu
        property bool canPaste: false
        // As Ctrl+C and Ctrl+X: a chosen comment first, else the words.
        readonly property bool chosen: ribbon.hub !== null && ribbon.hub.annotations.selection.length > 0
        onAboutToShow: canPaste = ribbon.canComment && ribbon.hub.canPaste()
        AtlasMenuItem {
            text: I18n.t("action.cut") + "\tCtrl+X"
            enabled: ribbon.canComment && clipboardMenu.chosen
            onTriggered: ribbon.hub.annotations.cutSelected()
        }
        AtlasMenuItem {
            iconName: "copy"
            text: I18n.t("action.copy") + "\tCtrl+C"
            enabled: ribbon.hasDocument && (ribbon.viewport.hasSelection || clipboardMenu.chosen)
            onTriggered: if (!ribbon.hub || !ribbon.hub.annotations.copySelected()) ribbon.viewport.copySelection()
        }
        AtlasMenuItem {
            text: I18n.t("action.copyJoined")
            enabled: ribbon.hasDocument && ribbon.viewport.hasSelection
            onTriggered: ribbon.viewport.copySelection(true)
        }
        AtlasMenuItem {
            iconName: "clipboard"
            text: I18n.t("action.paste") + "\tCtrl+V"
            enabled: ribbon.canComment && clipboardMenu.canPaste
            onTriggered: ribbon.hub.paste()
        }
        AtlasMenuItem {
            text: I18n.t("action.selectAll") + "\tCtrl+A"
            enabled: ribbon.hasDocument && ribbon.viewport.hasText
            onTriggered: ribbon.viewport.selectAll()
        }
        AtlasMenuItem {
            text: I18n.t("action.selectAllPage")
            enabled: ribbon.hasDocument && ribbon.viewport.hasText
            onTriggered: ribbon.viewport.selectAllOnPage()
        }
        AtlasMenuItem {
            text: I18n.t("action.deselectAll")
            enabled: ribbon.hasDocument && ribbon.viewport.hasSelection
            onTriggered: ribbon.viewport.clearSelection()
        }
    }
    AtlasMenu {
        id: shapesMenu
        Repeater {
            model: CommentTools.shapes
            delegate: AtlasMenuItem {
                required property int modelData
                iconName: CommentTools.entry(modelData).icon
                text: I18n.t(CommentTools.entry(modelData).key)
                choice: true
                on: ribbon.hasDocument && ribbon.viewport.tool === modelData
                onTriggered: {
                    ribbon.shapeTool = modelData
                    if (!on) ribbon.hub.useTool(modelData) // picked from a list, it stays chosen
                }
            }
        }
    }
    AtlasMenu {
        id: manageMenu
        AtlasMenuItem {
            iconName: "comment_multiple"
            text: I18n.t("comments.panel")
            choice: true
            on: preferences.navPanel === "comments"
            onTriggered: preferences.navPanel = on ? "" : "comments"
        }
        AtlasMenuItem {
            iconName: "options"
            text: I18n.t("format.panel")
            choice: true
            on: preferences.rightPanel === "format"
            onTriggered: preferences.rightPanel = on ? "" : "format"
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            iconName: "eye"
            text: I18n.t("comments.showAll") + "\tCtrl+8"
            enabled: ribbon.hub !== null && !ribbon.hub.annotations.showAll
            onTriggered: ribbon.hub.annotations.showAll = true
        }
        AtlasMenuItem {
            iconName: "eye_off"
            text: I18n.t("comments.hideAll") + "\tCtrl+Shift+8"
            enabled: ribbon.hub !== null && ribbon.hub.annotations.showAll
            onTriggered: ribbon.hub.annotations.showAll = false
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { text: I18n.t("comments.openNotes"); onTriggered: ribbon.hub.overlay.openAllNotes(ribbon.hub.annotations.idsWithText()) }
        AtlasMenuItem {
            text: I18n.t("comments.closeNotes")
            enabled: ribbon.hub !== null && ribbon.hub.overlay.openCount > 0
            onTriggered: ribbon.hub.overlay.closeAllNotes()
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            iconName: "arrow_import"
            text: I18n.t("comments.import")
            enabled: ribbon.hub !== null && ribbon.hub.annotations.canEdit
            onTriggered: ribbon.hub.importComments()
        }
        AtlasMenuItem {
            iconName: "text_bullet_list"
            text: I18n.t("comments.summarize")
            enabled: ribbon.hub !== null && ribbon.hub.comments.total > 0
            onTriggered: ribbon.hub.summarize()
        }
        AtlasMenuItem {
            iconName: "document_copy"
            text: I18n.t("save.flat")
            enabled: ribbon.hub !== null && ribbon.hub.comments.total > 0
            onTriggered: ribbon.flattenRequested()
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            text: I18n.t("comments.keepTool")
            // The pencil, the highlighter and the eraser always stay.
            enabled: ribbon.hub === null || CommentTools.stays.indexOf(ribbon.hub.view.tool) < 0
            choice: true
            on: preferences.keepTool
            onTriggered: preferences.keepTool = !on
        }
        AtlasMenuItem { iconName: "settings"; text: I18n.t("comments.preferences"); onTriggered: ribbon.preferencesRequested("commenting") }
    }
    AtlasMenu {
        id: exportMenu
        AtlasMenuItem { text: I18n.t("comments.exportAll") + "\tCtrl+L"; onTriggered: ribbon.hub.exportComments("all", false) }
        AtlasMenuItem {
            text: I18n.t("comments.exportShown")
            enabled: ribbon.hub !== null && ribbon.hub.comments.shown > 0 && ribbon.hub.comments.shown < ribbon.hub.comments.total
            onTriggered: ribbon.hub.exportComments("shown", false)
        }
        AtlasMenuItem {
            text: I18n.t("comments.exportSelected")
            enabled: ribbon.hub !== null && ribbon.hub.annotations.selection.length > 0
            onTriggered: ribbon.hub.exportComments("selected", false)
        }
        AtlasMenuItem { text: I18n.t("comments.exportHighlights") + "\tCtrl+I"; onTriggered: ribbon.hub.exportComments("all", true) }
    }
    AtlasMenu {
        id: zoomMenu
        AtlasMenuItem { iconName: "zoom_in"; text: I18n.t("zoom.in") + "\tCtrl++"; onTriggered: ribbon.viewport.zoomStep(1) }
        AtlasMenuItem { iconName: "zoom_out"; text: I18n.t("zoom.out") + "\tCtrl+-"; onTriggered: ribbon.viewport.zoomStep(-1) }
        AtlasMenuItem {
            text: I18n.t("cmd.marqueeZoom") + "\tAlt+5"
            choice: true
            on: ribbon.hasDocument && ribbon.viewport.tool === ReaderViewport.MarqueeTool
            onTriggered: ribbon.setTool(ReaderViewport.MarqueeTool)
        }
        AtlasMenuItem { text: I18n.t("zoom.zoomTo") + "\tCtrl+M"; onTriggered: ribbon.zoomToRequested() }
        AtlasMenuSeparator {}
        Repeater {
            model: AppState.zoomLevels
            delegate: AtlasMenuItem {
                required property var modelData
                text: I18n.t("cmd.zoomTo", I18n.isolate((Math.round(modelData * 10000) / 100) + "%"))
                onTriggered: ribbon.zoomTo(modelData)
            }
        }
    }
    AtlasMenu {
        id: fitMenu
        AtlasMenuItem {
            text: I18n.t("zoom.actualSize") + "\tCtrl+1"
            choice: true
            on: ribbon.viewport !== null && ribbon.viewport.fitMode === ReaderViewport.None && Math.abs(ribbon.viewport.zoom - 1) < 0.001
            onTriggered: ribbon.viewport.actualSize()
        }
        AtlasMenuItem {
            text: I18n.t("zoom.fitPage") + "\tCtrl+0"
            choice: true
            on: ribbon.viewport !== null && ribbon.viewport.fitMode === ReaderViewport.Page
            onTriggered: ribbon.viewport.fitMode = ReaderViewport.Page
        }
        AtlasMenuItem {
            text: I18n.t("zoom.fitWidth") + "\tCtrl+2"
            choice: true
            on: ribbon.viewport !== null && ribbon.viewport.fitMode === ReaderViewport.Width
            onTriggered: ribbon.viewport.fitMode = ReaderViewport.Width
        }
        AtlasMenuItem {
            text: I18n.t("zoom.fitHeight")
            choice: true
            on: ribbon.viewport !== null && ribbon.viewport.fitMode === ReaderViewport.Height
            onTriggered: ribbon.viewport.fitMode = ReaderViewport.Height
        }
        AtlasMenuItem {
            text: I18n.t("zoom.fitVisible") + "\tCtrl+3"
            onTriggered: ribbon.viewport.fitVisible()
        }
    }
    AtlasMenu {
        id: rotateMenu
        AtlasMenuItem { iconName: "arrow_rotate_clockwise"; text: I18n.t("cmd.rotateClockwise") + "\tCtrl+Shift++"; onTriggered: ribbon.viewport.rotateView(1) }
        AtlasMenuItem { iconName: "arrow_rotate_counterclockwise"; text: I18n.t("cmd.rotateCounterclockwise") + "\tCtrl+Shift+-"; onTriggered: ribbon.viewport.rotateView(-1) }
    }
    AtlasMenu {
        id: colorsMenu
        Repeater {
            model: Theme.readingChoices
            delegate: AtlasMenuItem {
                required property int modelData
                text: I18n.t("view.colors." + modelData)
                choice: true
                on: !Theme.followsContrast && preferences.readingColors === modelData
                onTriggered: {
                    if (Theme.followsContrast) preferences.contrastPages = false
                    preferences.readingColors = modelData
                }
            }
        }
        AtlasMenuItem {
            applies: Theme.highContrast
            text: I18n.t("view.contrastPages")
            choice: true
            on: preferences.contrastPages
            onTriggered: preferences.contrastPages = true
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { text: I18n.t("view.chooseColors"); onTriggered: ribbon.preferencesRequested("accessibility") }
    }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: ribbonMenu.popup() }
    AtlasMenu {
        id: ribbonMenu
        AtlasMenuItem {
            text: I18n.t("ribbon.collapse") + "\tCtrl+F11"
            choice: true
            on: ribbon.collapsed
            onTriggered: ribbon.togglePinned()
        }
    }
    AtlasMenu {
        id: viewSettingMenu
        StatusBarMenu {}
        PanelsMenu {}
        AtlasMenuItem { text: I18n.t("cmd.pageGaps"); choice: true; on: preferences.pageGaps; onTriggered: preferences.pageGaps = !preferences.pageGaps }
        AtlasMenuItem { iconName: "library"; text: I18n.t("nav.library"); onTriggered: readerController.showLibrary() }
        AtlasMenuItem {
            text: I18n.t("cmd.fullScreen") + "\tF11"
            choice: true
            on: AppState.fullScreen
            onTriggered: AppState.fullScreen = !AppState.fullScreen
        }
    }
}
