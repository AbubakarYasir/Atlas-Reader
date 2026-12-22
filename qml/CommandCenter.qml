import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Command Center (Foxit title-bar search; N5.3). A magnifier in the title bar
// opens into a search field (Alt+Q or click). Results in four groups:
// commands (with their shortcuts), settings, bookmarks in the open book, books in
// the library, and a search of the open book for the words themselves. Before anything
// is typed, the commands used last. ↑/↓ move, Enter runs, Esc closes. Commands are
// matched by their label in the interface language and in English, so either works.
Item {
    id: center

    property bool hasDocument: false
    property var bookmarks: null          // BookmarkModel of the current tab, or null
    property var whyNot: (id) => ""          // why a command can do nothing now, as a "why." key; "" when it can
    property var settingsFor: (words, most) => [] // rows {page, title, detail} of Preferences
    signal settingRequested(string page, string title)
    signal opening()
    signal commandRequested(string command)
    signal bookRequested(string documentId, string path)
    signal bookmarkRequested(var found)
    signal textRequested(string words)

    readonly property bool active: field.visible
    implicitWidth: active ? Math.min(360, Math.max(220, parent ? parent.width * 0.32 : 300)) : button.implicitWidth
    implicitHeight: Theme.qatButton

    // id, label key, shortcut, icon, needs an open document
    readonly property var commands: baseCommands.concat(CommentTools.all.map(
        t => ({ id: "comment:" + t.tool, key: t.key, keys: t.keys, letter: t.letter, icon: t.icon, doc: true })))
        .concat(I18n.languages.map(l => ({ id: "language:" + l.code, key: "cmd.language", name: l.name, icon: "local_language", doc: false,
                                           words: I18n.fold(l.english + " language " + l.name) })))
    function labelOf(command) { return command.name ? I18n.t(command.key, I18n.isolate(command.name)) : I18n.t(command.key) }
    readonly property var baseCommands: [
        { id: "open", key: "action.openPdf", keys: "Ctrl+O", icon: "folder_open", doc: false },
        { id: "addFolder", key: "library.addFolder", keys: "Ctrl+Shift+O", icon: "folder_add", doc: false },
        { id: "library", key: "nav.library", keys: "", icon: "library", doc: false },
        { id: "setDefault", key: "defaultApp.set", keys: "", icon: "document", doc: false },
        { id: "touchMode", key: "cmd.mouseTouch", keys: "", icon: "tablet", doc: false },
        { id: "mode:light", key: "cmd.lightMode", keys: "", icon: "weather_sunny", doc: false },
        { id: "mode:dark", key: "cmd.darkMode", keys: "", icon: "weather_moon", doc: false },
        { id: "mode:system", key: "cmd.systemMode", keys: "", icon: "desktop", doc: false },
        { id: "ribbon", key: "ribbon.collapse", keys: "Ctrl+F11", icon: "chevron_up", doc: false },
        { id: "status:0", key: "cmd.statusShow", keys: "", icon: "options", doc: false },
        { id: "status:1", key: "cmd.statusAuto", keys: "", icon: "options", doc: false },
        { id: "status:2", key: "cmd.statusHide", keys: "", icon: "options", doc: false },
        { id: "rescan", key: "library.rescan", keys: "F5", icon: "arrow_sync", doc: false },
        { id: "shortcuts", key: "shortcuts.title", keys: "", icon: "keyboard", doc: false },
        { id: "preferences", key: "prefs.title", keys: "Ctrl+K", icon: "settings", doc: false },
        { id: "checkUpdates", key: "updates.check", keys: "", icon: "arrow_sync", doc: false },
        { id: "skins", key: "prefs.skins", keys: "", icon: "paint_brush", doc: false },
        { id: "about", key: "cmd.about", keys: "", icon: "info", doc: false },
        { id: "fullScreen", key: "cmd.fullScreen", keys: "F11", icon: "full_screen_maximize", doc: false },
        { id: "bookmark", key: "bookmarks.add", keys: "Ctrl+B", icon: "bookmark", doc: true },
        { id: "autoBookmarks", key: "autoBookmarks.title", keys: "", icon: "text_bullet_list_tree", doc: true },
        { id: "bookmarksPanel", key: "panel.bookmarks", keys: "", icon: "bookmark", doc: true },
        { id: "commentsPanel", key: "panel.comments", keys: "", icon: "comment_multiple", doc: true },
        { id: "formatPanel", key: "format.panel", keys: "", icon: "options", doc: true },
        { id: "importComments", key: "comments.import", keys: "", icon: "arrow_import", doc: true },
        { id: "exportComments", key: "comments.export", keys: "Ctrl+L", icon: "arrow_export", doc: true },
        { id: "exportHighlights", key: "comments.exportHighlights", keys: "Ctrl+I", icon: "arrow_export", doc: true },
        { id: "summarizeComments", key: "comments.summarize", keys: "", icon: "text_bullet_list", doc: true },
        { id: "previousComment", key: "comments.previous", keys: "Shift+F8", icon: "chevron_up", doc: true },
        { id: "nextComment", key: "comments.next", keys: "F8", icon: "chevron_down", doc: true },
        { id: "showComments", key: "comments.showAll", keys: "Ctrl+8", icon: "comment_multiple", doc: true },
        { id: "hideComments", key: "comments.hideAll", keys: "Ctrl+Shift+8", icon: "comment_multiple", doc: true },
        { id: "signaturesPanel", key: "panel.signatures", keys: "", icon: "signature", doc: true },
        { id: "pagesPanel", key: "panel.pages", keys: "", icon: "document_copy", doc: true },
        { id: "togglePanels", key: "panel.navigation", keys: "F4", icon: "panel_left", doc: true },
        { id: "find", key: "find.title", keys: "Ctrl+F", icon: "search", doc: true },
        { id: "search", key: "panel.search", keys: "Ctrl+Shift+F", icon: "search_square", doc: false },
        { id: "save", key: "save.qat", keys: "Ctrl+S", icon: "save", doc: true },
        { id: "saveAs", key: "save.copyNext", keys: "Ctrl+Shift+S", icon: "save", doc: true },
        { id: "saveCopy", key: "save.copy", keys: "", icon: "document_copy", doc: true },
        { id: "revert", key: "save.revert", keys: "", icon: "history", doc: true },
        { id: "saveFlat", key: "save.flat", keys: "", icon: "document_copy", doc: true },
        { id: "exportBookmarks", key: "exchange.export", keys: "", icon: "arrow_export", doc: true },
        { id: "importBookmarks", key: "exchange.import", keys: "", icon: "arrow_import", doc: true },
        { id: "undo", key: "action.undo", keys: "Ctrl+Z", icon: "arrow_undo", doc: true },
        { id: "redo", key: "action.redo", keys: "Ctrl+Y", icon: "arrow_redo", doc: true },
        { id: "goToPage", key: "nav.goToPage", keys: "Ctrl+G", icon: "document", doc: true },
        { id: "firstPage", key: "nav.firstPage", keys: "Ctrl+Home", icon: "arrow_previous", doc: true },
        { id: "lastPage", key: "nav.lastPage", keys: "Ctrl+End", icon: "arrow_next", doc: true },
        { id: "nextPage", key: "nav.nextPage", keys: "Ctrl+Page Down", icon: "chevron_right", doc: true },
        { id: "previousPage", key: "nav.previousPage", keys: "Ctrl+Page Up", icon: "chevron_left", doc: true },
        { id: "nextView", key: "nav.nextView", keys: "Alt+Right", icon: "arrow_right", doc: true },
        { id: "singlePage", key: "cmd.singlePage", keys: "", icon: "document_one_page", doc: true },
        { id: "continuous", key: "cmd.continuous", keys: "", icon: "document_page_break", doc: true },
        { id: "facing", key: "cmd.facing", keys: "", icon: "book", doc: true },
        { id: "continuousFacing", key: "cmd.continuousFacing", keys: "", icon: "document_landscape_split", doc: true },
        { id: "coverPage", key: "cmd.coverPage", keys: "", icon: "book_open", doc: true },
        { id: "reverseView", key: "cmd.reverseView", keys: "", icon: "arrow_bidirectional_left_right", doc: true },
        { id: "colors0", key: "view.colors.0", keys: "", icon: "weather_sunny", doc: true },
        { id: "colors1", key: "view.colors.1", keys: "", icon: "weather_sunny", doc: true },
        { id: "colors2", key: "view.colors.2", keys: "", icon: "weather_moon", doc: true },
        { id: "colors3", key: "view.colors.3", keys: "", icon: "accessibility", doc: true },
        { id: "colors4", key: "view.colors.4", keys: "", icon: "weather_sunny", doc: true },
        { id: "colors5", key: "view.colors.5", keys: "", icon: "color", doc: true },
        { id: "colors6", key: "view.colors.6", keys: "", icon: "weather_moon", doc: true },
        { id: "colors7", key: "view.colors.7", keys: "", icon: "accessibility", doc: true },
        { id: "pageGaps", key: "cmd.pageGaps", keys: "", icon: "document_one_page", doc: false },
        { id: "copyJoined", key: "action.copyJoined", keys: "", icon: "copy", doc: true },
        { id: "copy", key: "action.copy", keys: "Ctrl+C", icon: "copy", doc: true },
        { id: "cut", key: "action.cut", keys: "Ctrl+X", icon: "cut", doc: true },
        { id: "paste", key: "action.paste", keys: "Ctrl+V", icon: "clipboard", doc: true },
        { id: "commentProperties", key: "comment.properties", keys: "", icon: "options", doc: true },
        { id: "selectAll", key: "action.selectAll", keys: "Ctrl+A", icon: "cursor", doc: true },
        { id: "selectAllPage", key: "action.selectAllPage", keys: "", icon: "cursor", doc: true },
        { id: "textCursor", key: "cmd.textCursor", keys: "F7", icon: "text_t", doc: true },
        { id: "readingRuler", key: "cmd.readingRuler", keys: "", icon: "ruler", doc: true },
        { id: "wordCount", key: "wordCount.title", keys: "", icon: "text_word_count", doc: true },
        { id: "marqueeZoom", key: "cmd.marqueeZoom", keys: "Alt+5", icon: "zoom_in", doc: true },
        { id: "previousView", key: "nav.previousView", keys: "Alt+Left", icon: "arrow_left", doc: true },
        { id: "zoomIn", key: "zoom.in", keys: "Ctrl++", icon: "zoom_in", doc: true },
        { id: "zoomOut", key: "zoom.out", keys: "Ctrl+-", icon: "zoom_out", doc: true },
        { id: "zoomTo", key: "zoom.zoomTo", keys: "Ctrl+M", icon: "zoom_in", doc: true },
        { id: "actualSize", key: "zoom.actualSize", keys: "Ctrl+1", icon: "ratio_one_to_one", doc: true },
        { id: "fitPage", key: "zoom.fitPage", keys: "Ctrl+0", icon: "page_fit", doc: true },
        { id: "fitWidth", key: "zoom.fitWidth", keys: "Ctrl+2", icon: "arrow_autofit_width", doc: true },
        { id: "fitHeight", key: "zoom.fitHeight", keys: "", icon: "arrow_autofit_height", doc: true },
        { id: "fitVisible", key: "zoom.fitVisible", keys: "Ctrl+3", icon: "arrow_autofit_width", doc: true },
        { id: "rotateClockwise", key: "cmd.rotateClockwise", keys: "Ctrl+Shift++", icon: "arrow_rotate_clockwise", doc: true },
        { id: "rotateCounterclockwise", key: "cmd.rotateCounterclockwise", keys: "Ctrl+Shift+-", icon: "arrow_rotate_counterclockwise", doc: true },
        { id: "hand", key: "cmd.hand", keys: "Alt+3", icon: "hand_left", doc: true },
        { id: "selectText", key: "cmd.selectText", keys: "Alt+6", icon: "cursor", doc: true },
        { id: "snapshot", key: "cmd.snapshot", keys: "Alt+7", icon: "screenshot", doc: true },
        { id: "readMode", key: "cmd.readMode", keys: "Ctrl+H", icon: "book_open", doc: true },
        { id: "autoScroll", key: "cmd.autoScroll", keys: "Ctrl+Shift+H", icon: "arrow_down", doc: true },
        { id: "closeTab", key: "tab.closeThis", keys: "Ctrl+W", icon: "dismiss", doc: true },
        { id: "reopenTab", key: "tab.reopen", keys: "Ctrl+Shift+T", icon: "history", doc: false },
        { id: "closeAll", key: "tab.closeAll", keys: "Ctrl+Shift+W", icon: "dismiss", doc: false },
        { id: "exit", key: "backstage.exit", keys: "Ctrl+Q", icon: "door_arrow_right", doc: false }
    ]

    // ---- matching (case and Arabic/Urdu marks ignored; word starts rank first)
    function score(label, query) {
        const text = I18n.fold(label)
        if (text === query || text === query + "…") return 4
        if (text.startsWith(query)) return 3
        if (text.indexOf(" " + query) >= 0) return 2
        if (text.indexOf(query) >= 0) return 1
        return 0
    }
    function rowOf(command, kind) {
        const why = command.doc && !center.hasDocument ? "noBook" : center.whyNot(command.id)
        return { kind: kind, title: labelOf(command), detail: why.length > 0 ? I18n.t("why." + why) : I18n.ltr(command.keys || ""),
                 icon: command.icon, enabled: why.length === 0, payload: command.id }
    }

    property var results: []      // [{kind, title, detail, icon, enabled, payload}]
    property int current: 0
    property int requestId: 0
    property bool allCommands: false

    function refresh() {
        const query = I18n.fold(field.text.trim())
        const rows = []
        ++requestId            // late book results for an older query are dropped
        bookRows = []
        current = 0
        if (query.length === 0) {
            results = preferences.recentCommands.map(id => commands.find(c => c.id === id)).filter(c => c).map(c => rowOf(c, "recent"))
            return
        }
        const matches = []
        for (const command of commands) {
            const label = labelOf(command)
            const s = Math.max(score(label, query), score(I18n.english(command.key), query), score(command.words || command.id, query))
            if (s > 0) matches.push({ s: s, command: command })
        }
        matches.sort((a, b) => b.s - a.s)
        const shown = allCommands || matches.length <= 9 ? matches : matches.slice(0, 8)
        for (const m of shown) rows.push(rowOf(m.command, "command"))
        if (shown.length < matches.length)
            rows.push({ kind: "command", title: I18n.t("commandCenter.more", matches.length), detail: "", icon: "chevron_down", enabled: true, payload: "" })
        for (const s of center.settingsFor(field.text, 5))
            rows.push({ kind: "setting", title: s.title, detail: s.detail, icon: "settings", enabled: true, payload: s })
        if (center.bookmarks) {
            for (const b of center.bookmarks.findBookmarks(field.text, 6)) {
                rows.push({ kind: "bookmark", title: b.title, detail: b.breadcrumb, icon: "bookmark",
                            enabled: true, payload: b })
            }
        }
        if (center.hasDocument) rows.push({ kind: "text", title: I18n.t("commandCenter.findText", I18n.isolate(field.text.trim())), detail: "", icon: "search",
                                            enabled: true, payload: field.text.trim() })
        results = rows
        while (current < rows.length - 1 && !rows[current].enabled) ++current
        libraryController.findBooks(field.text, requestId, 6)
    }
    property var bookRows: []
    Connections {
        target: libraryController
        function onBooksFound(id, books) {
            if (id !== center.requestId || !center.active) return
            const rows = center.results.filter(r => r.kind !== "book" && r.kind !== "text")
            const last = center.results.filter(r => r.kind === "text")
            center.bookRows = books.map(b => ({ kind: "book", title: b.title.length > 0 ? b.title : b.path.split(/[\\/]/).pop(),
                                                 detail: b.author, icon: "book", enabled: true, payload: b }))
            center.results = rows.concat(center.bookRows, last)
        }
    }

    // Where the keyboard was before the search opened; it goes back there on
    // close. Otherwise the hidden field kept (and after a dialog, regained)
    // focus, and Ctrl+Z, Delete and the arrow keys went into it.
    property Item returnFocus: null
    function open() {
        if (!field.visible) returnFocus = Window.activeFocusItem
        center.opening()
        field.visible = true
        field.text = ""
        allCommands = false
        refresh()
        field.forceActiveFocus()
        popup.open()
    }
    function setQuery(text) { field.text = text }   // visual QA (--show command:<text>)
    function close() {
        popup.close()
        field.visible = false
        field.focus = false
        field.text = ""
        const target = returnFocus
        returnFocus = null
        if (target && target.visible && target.enabled) target.forceActiveFocus(Qt.OtherFocusReason)
        else center.focusFallbackRequested()
    }
    signal focusFallbackRequested()
    function run(index) {
        const row = results[index]
        if (!row || !row.enabled) return
        if (row.payload === "") { // the row that shows the rest of the commands
            allCommands = true
            refresh()
            current = index
            list.positionViewAtIndex(index, ListView.Beginning)
            return
        }
        close()
        if (row.kind === "command" || row.kind === "recent") {
            preferences.addRecentCommand(row.payload)
            center.commandRequested(row.payload)
        } else if (row.kind === "setting") center.settingRequested(row.payload.page, row.payload.title)
        else if (row.kind === "book") center.bookRequested(row.payload.documentId, row.payload.path)
        else if (row.kind === "text") center.textRequested(row.payload)
        else center.bookmarkRequested(row.payload)
    }
    function move(step) {
        if (results.length === 0) return
        let next = current
        for (let i = 0; i < results.length; ++i) {
            next = (next + step + results.length) % results.length
            if (results[next].enabled) break
        }
        current = next
        list.positionViewAtIndex(current, ListView.Contain)
        const row = results[current]
        field.Accessible.announce([row.title, row.detail].filter(s => s).join(", "))
    }
    Timer {   // once the books have answered too
        id: tellResults
        interval: 700
        onTriggered: if (field.activeFocus && field.text.trim().length > 0)
            field.Accessible.announce(results.length === 0 ? I18n.t("commandCenter.none")
                                                           : I18n.t("find.total", results.length) + ", " + results[current].title)
    }

    AtlasIconButton {
        id: button
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        visible: !center.active
        implicitWidth: Theme.qatButton
        implicitHeight: Theme.qatButton
        iconSize: 16
        iconName: "search"
        iconColor: Theme.titleBarText
        hoverColor: Theme.titleBarHover
        cornerRadius: Theme.radiusSmall
        text: I18n.t("commandCenter.open")
        shortcutHint: "Alt+Q"
        onClicked: center.open()
    }

    TextField {
        id: field
        ContextMenu.menu: AtlasTextMenu { id: fieldMenu; editor: field }
        visible: false
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        // The magnifier sits at the start of the field in either direction.
        leftPadding: I18n.rtl ? Theme.sm : 30
        rightPadding: I18n.rtl ? 30 : Theme.sm
        placeholderText: I18n.t("commandCenter.placeholder")
        placeholderTextColor: Theme.muted
        color: Theme.ink
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.family: I18n.contentFamily(text) || I18n.uiFamily
        font.pixelSize: Theme.fontCaption
        verticalAlignment: TextInput.AlignVCenter
        Accessible.role: Accessible.EditableText
        Accessible.name: I18n.t("commandCenter.open")
        background: Rectangle {
            radius: Theme.radiusSmall
            color: Theme.raised
            border.width: field.activeFocus ? Theme.fieldFocusLine : 1
            border.color: field.activeFocus ? Theme.focusRing : Theme.controlBorder
        }
        IconImage {
            x: I18n.rtl ? field.width - width - 9 : 9
            anchors.verticalCenter: parent.verticalCenter
            source: Theme.icon("search")
            sourceSize.width: 14; sourceSize.height: 14
            color: Theme.muted
        }
        onTextChanged: { center.allCommands = false; center.refresh(); tellResults.restart() }
        Keys.onDownPressed: center.move(1)
        Keys.onUpPressed: center.move(-1)
        Keys.onReturnPressed: center.run(center.current)
        Keys.onEnterPressed: center.run(center.current)
        Keys.onEscapePressed: center.close()
        onActiveFocusChanged: if (!activeFocus && !fieldMenu.visible && popup.opened) closeTimer.start()
    }
    Timer { id: closeTimer; interval: 150; onTriggered: if (!field.activeFocus) center.close() }

    Popup {
        id: popup
        y: center.height + 4
        // The center sits at the far end of the title bar, so the list opens inward.
        x: I18n.rtl ? 0 : center.width - width
        width: Math.max(center.width, 420)
        height: Math.min(contentColumn.implicitHeight + 2 * padding, 460)
        padding: 4
        closePolicy: Popup.CloseOnPressOutsideParent
        onClosed: if (field.visible && !field.activeFocus) center.close()
        background: TipSurface {}
        contentItem: ColumnLayout {
            id: contentColumn
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.margins: Theme.sm
                visible: center.results.length === 0
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignLeft
                color: Theme.muted
                font.pixelSize: Theme.fontCaption
                text: field.text.trim().length === 0 ? I18n.t("commandCenter.hint") : I18n.t("commandCenter.none")
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 440)
                visible: count > 0
                clip: true
                model: center.results
                currentIndex: center.current
                interactive: contentHeight > height
                Accessible.role: Accessible.List
                Accessible.name: I18n.t("commandCenter.results")
                delegate: Column {
                    id: entry
                    required property int index
                    required property var modelData
                    width: ListView.view.width
                    // Group heading above the first row of each kind.
                    Label {
                        visible: entry.index === 0 || center.results[entry.index - 1].kind !== entry.modelData.kind
                        width: parent.width
                        topPadding: entry.index === 0 ? 2 : Theme.sm
                        bottomPadding: 2
                        leftPadding: Theme.sm
                        rightPadding: Theme.sm
                        horizontalAlignment: Text.AlignLeft
                        text: I18n.t(entry.modelData.kind === "command" ? "commandCenter.commands"
                                   : entry.modelData.kind === "recent" ? "commandCenter.recent"
                                   : entry.modelData.kind === "setting" ? "commandCenter.settings"
                                   : entry.modelData.kind === "book" ? "commandCenter.books"
                                   : entry.modelData.kind === "text" ? "commandCenter.text" : "commandCenter.bookmarks")
                        color: Theme.muted
                        font.family: I18n.uiFamily
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                AbstractButton {
                    id: row
                    readonly property int index: entry.index
                    readonly property var modelData: entry.modelData
                    readonly property bool isCommand: modelData.kind === "command" || modelData.kind === "recent"
                    width: parent.width
                    implicitHeight: Math.max(30, rowLayout.implicitHeight + 8)
                    enabled: modelData.enabled
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title
                    Accessible.description: modelData.detail || ""
                    Accessible.selected: index === center.current
                    onHoveredChanged: if (hovered && enabled) center.current = index
                    onClicked: center.run(index)
                    background: Rectangle {
                        radius: Theme.radiusSmall
                        color: row.index === center.current ? Theme.selectedRow : "transparent"
                        border.width: Theme.markWidth(false, row.index === center.current, false)
                        border.color: Theme.markColor(false)
                    }
                    contentItem: RowLayout {
                        id: rowLayout
                        spacing: Theme.sm
                        IconImage {
                            Layout.leftMargin: Theme.sm
                            source: Theme.icon(row.modelData.icon)
                            // Icons that point along the pages turn round with the interface.
                            mirror: I18n.rtl && ["arrow_previous", "arrow_next", "arrow_left", "arrow_export", "arrow_import", "panel_left"].indexOf(row.modelData.icon) >= 0
                            sourceSize.width: 16; sourceSize.height: 16
                            color: row.enabled ? Theme.ink : Qt.alpha(Theme.ink, 0.38)
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: row.modelData.title
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                horizontalAlignment: Text.AlignLeft
                                color: row.enabled ? Theme.ink : Qt.alpha(Theme.ink, 0.38)
                                font.family: I18n.contentFamily(row.modelData.title) || I18n.uiFamily
                                font.pixelSize: Theme.fontBody
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: !row.isCommand && (row.modelData.detail || "").length > 0
                                text: row.modelData.detail || ""
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                horizontalAlignment: Text.AlignLeft
                                color: Theme.muted
                                font.family: I18n.contentFamily(text) || I18n.uiFamily
                                font.pixelSize: Theme.fontCaption
                            }
                        }
                        Text {   // shortcut: keys read left to right in every language
                            Layout.rightMargin: Theme.sm
                            visible: row.isCommand && row.modelData.detail.length > 0
                            text: row.modelData.detail
                            color: Theme.muted
                            font.pixelSize: Theme.fontCaption
                            LayoutMirroring.enabled: false
                        }
                    }
                }
                }
            }
        }
    }
}
