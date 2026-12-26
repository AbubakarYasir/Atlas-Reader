import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Atlas.Reader

// Composes the application window. Views live in their own files; tokens in
// Theme, strings in I18n (docs/DESIGN.md §11).
ApplicationWindow {
    id: root

    // As it was left (AppPreferences).
    readonly property rect firstPlace: preferences.windowPlace(1280, 820)
    x: firstPlace.x
    y: firstPlace.y
    width: firstPlace.width
    height: firstPlace.height
    // On a small screen at a large scale it can be as small as the screen.
    minimumWidth: Math.min(760, Screen.desktopAvailableWidth)
    minimumHeight: Math.min(560, Screen.desktopAvailableHeight)
    visibility: preferences.windowMaximized ? Window.Maximized : Window.Windowed
    function savePlace() {
        if (visibility === Window.Windowed) preferences.saveWindowPlace(Qt.rect(x, y, width, height), false)
        else if (visibility === Window.Maximized) preferences.saveWindowPlace(Qt.rect(0, 0, 0, 0), true)
    }
    Timer { id: placeTimer; interval: 600; onTriggered: root.savePlace() }
    onXChanged: placeTimer.restart()
    onYChanged: placeTimer.restart()
    onWidthChanged: placeTimer.restart()
    onHeightChanged: placeTimer.restart()
    color: Theme.canvas
    // Full screen goes back to what the window was before, maximised or not.
    property int beforeFullScreen: Window.Windowed
    Connections {
        target: AppState
        function onFullScreenChanged() {
            if (AppState.fullScreen) {
                root.beforeFullScreen = root.visibility === Window.Maximized ? Window.Maximized : Window.Windowed
                root.visibility = Window.FullScreen
            } else {
                readerDialogs.notices.takeBack(I18n.t("view.hiddenTabs"))
                if (root.visibility === Window.FullScreen) root.visibility = root.beforeFullScreen
            }
        }
    }
    // Windows itself can end it (Win+Down).
    onVisibilityChanged: visibility => {
        placeTimer.restart()
        if (AppState.fullScreen && [Window.Windowed, Window.Maximized].indexOf(visibility) >= 0) AppState.fullScreen = false
    }
    // Foxit-style custom title bar; --native-frame keeps the system caption. Qt 6.10 also draws a title
    // bar that is never seen, each time the window is maximised, and reads every font of the PC for its
    // buttons: two seconds at the start. So Qt hears of the buttons once the fonts are read (WindowFrame).
    flags: nativeFrame ? Qt.Window : (Qt.Window | Qt.FramelessWindowHint | Qt.CustomizeWindowHint | Qt.WindowSystemMenuHint)
    readonly property bool customFrame: !nativeFrame && !AppState.fullScreen
    readonly property var activeViewport: inReader && reader.currentTab && reader.currentTab.ready ? reader.currentTab.viewport : null
    title: readerController.activeIndex >= 0 && reader.currentTab
        ? reader.currentTab.title + " - " + I18n.t("app.name")
        : I18n.t("library.title") + " - " + I18n.t("app.name")

    font.family: I18n.uiFamily
    font.pixelSize: Theme.fontBody

    palette: Theme.whole(Theme.windowPalette)

    LayoutMirroring.enabled: I18n.rtl
    LayoutMirroring.childrenInherit: true

    // Bundled fonts (assets/fonts, OFL) are registered in main.cpp before the
    // engine starts; a FontLoader here would rebuild the font database (N1-03).

    Binding { target: I18n; property: "language"; value: preferences.language }
    Binding { target: Theme; property: "dark"; value: preferences.dark }
    Binding { target: Theme; property: "touch"; value: preferences.touchMode }
    Binding { target: Theme; property: "scriptExtra"; value: 0 }
    Binding { target: Theme; property: "reducedMotion"; value: !atlasSystem.animations }
    Binding { target: Theme; property: "colorful"; value: preferences.skin === "colorful" }
    Binding { target: Theme; property: "themeColor"; value: preferences.themeColor }
    Binding { target: Theme; property: "readingColors"; value: preferences.readingColors }
    Binding { target: Theme; property: "contrastPages"; value: preferences.contrastPages }
    Binding { target: Theme; property: "ownPaper"; value: preferences.ownPaper }
    Binding { target: Theme; property: "ownInk"; value: preferences.ownInk }

    SharedTip {}

    // F6 goes from part to part of the window, as in Windows programs: ribbon, tabs, panel, page.
    function nextPart(step) {
        const parts = [titleBar, ribbon, documentTabs].concat(root.inReader && reader.currentTab ? reader.currentTab.parts() : libraryView.get().parts().concat(libraryPanel.item ? [libraryPanel.item] : []), [readerDialogs.notices.actionButton, readerDialogs.notices.closeButton])
            .filter(part => part.visible && part.enabled)
        const from = parts.findIndex(part => root.hasKeyboard(part))
        for (let i = 1; i <= parts.length; ++i) {
            const part = parts[(Math.max(from, step > 0 ? -1 : 0) + step * i + parts.length * 2) % parts.length]
            if (part.autoHide && !part.shown) part.asked = true // a status bar that hides itself
            if (root.enterPart(part)) return
        }
    }
    function isInside(item, part) { for (let up = item; up; up = up.parent) if (up === part) return true; return false }
    function hasKeyboard(part) { return isInside(root.activeFocusItem, part) }
    function enterPart(part) {
        const first = part.firstStop ? part.firstStop() : part.activeFocusOnTab || part === root.activeViewport ? part : part.nextItemInFocusChain(true)
        if (!first || !isInside(first, part)) return false
        first.forceActiveFocus(Qt.TabFocusReason)
        return true
    }
    function openBackstage(page) {
        backstage.get().page = page
        backstage.visible = true
    }
    function enterPage() {
        if (root.activeViewport) root.activeViewport.forceActiveFocus(Qt.TabFocusReason)
        else libraryView.get().focusDefault()
    }
    // Qt gives the keys of this window also to the windows opened over it. There they would work
    // on the book behind, or stand in the way of the same key: Esc then closed nothing.
    component WindowKey: Shortcut {
        property bool when: true
        enabled: when && atlasAccessibility.keyboardWindow === root
    }
    // F10 goes to the ribbon and back, as in Office and Foxit.
    WindowKey { sequence: "F10"; when: !(AppState.fullScreen && root.inReader) && !backstage.visible; onActivated: if (root.hasKeyboard(ribbon) || !root.enterPart(ribbon)) root.enterPage() }
    WindowKey {
        sequence: "Ctrl+Shift+F5"
        when: root.activeViewport !== null
        onActivated: {
            reader.currentTab.openPanel(preferences.navPanel || AppState.lastPanel)
            Qt.callLater(() => root.enterPart(reader.currentTab.openNavPanel))
        }
    }
    WindowKey { sequence: "F6"; onActivated: root.nextPart(1) }
    WindowKey { sequence: "Shift+F6"; onActivated: root.nextPart(-1) }

    // Atlas closes once a running save is done; a failed save keeps it open to say why.
    property bool closeAfterSave: false
    property bool leaving: false // closing every tab was agreed to
    function asksToCloseAll() { return preferences.askBeforeCloseAll && readerController.rowCount() > 1 }
    function closeAllTabs() {
        if (asksToCloseAll()) readerDialogs.askCloseAll(false)
        else readerController.closeAll()
    }
    Connections {
        target: readerDialogs
        function onCloseAllAgreed(leaving) {
            if (leaving) { root.leaving = true; root.close() } else readerController.closeAll()
        }
    }
    onClosing: (close) => {
        savePlace()
        // Tabs that come back at the next start are not lost, so nothing is asked then.
        if (!leaving && !readerController.restoreEnabled && !readerController.sessionEnding && asksToCloseAll()) {
            close.accepted = false
            readerDialogs.askCloseAll(true)
            return
        }
        if (!readerController.held) return
        close.accepted = false
        closeAfterSave = true
        readerController.announceHeld()
    }
    Connections {
        target: readerController
        function onReleased(saved) {
            if (!saved) root.closeAfterSave = false
            else if (root.closeAfterSave && !readerController.held) root.close()
        }
        function onCloseCancelled() { root.closeAfterSave = false; root.leaving = false; updates.stayOpen() }
    }

    readonly property bool inReader: readerController.activeIndex >= 0
    // The open book's bookmark model: target of Undo/Redo and Command Center.
    readonly property var currentBookmarks: inReader && reader.currentTab && reader.currentTab.ready ? reader.currentTab.bookmarks : null

    // The open book's comments, and the one Undo for them and the bookmarks.
    readonly property var currentHub: currentBookmarks ? reader.currentTab.commentHub : null
    readonly property var currentHistory: currentHub ? currentHub.history : null

    // Why a command would do nothing now, for the title bar's search.
    function whyNot(id) {
        switch (id) {
        case "reopenTab": return readerController.canReopen ? "" : "noClosed"
        case "closeAll": return readerController.hasSessions ? "" : "noTabs"
        case "setDefault": return !atlasSystem.installed ? "notInstalled" : atlasSystem.defaultPdfReader ? "isDefault" : ""
        }
        const hub = root.currentHub
        const view = root.activeViewport
        if (!hub || !view) return ""
        const chosen = hub.annotations.selectionInfo.count > 0
        switch (id) {
        case "undo": return titleBar.canUndo ? "" : "nothingUndo"
        case "redo": return titleBar.canRedo ? "" : "nothingRedo"
        case "copy": return chosen || view.hasSelection ? "" : "noSelection"
        case "copyJoined": return view.hasSelection ? "" : "noSelection"
        case "cut": case "commentProperties": return chosen ? "" : "noComment"
        case "paste": return hub.canPaste() ? "" : "emptyClipboard"
        case "previousView": return view.canGoBack ? "" : "noView"
        case "nextView": return view.canGoForward ? "" : "noView"
        case "save": return reader.currentTab.canSave ? "" : "saved"
        case "revert": return reader.currentTab.canRevert ? "" : "saved"
        }
        return ""
    }

    // Search inside the books, beside the Library.
    function searchLibrary() {
        libraryPanel.active = true
        libraryPanel.item.focusField("")
    }
    function closeLibrarySearch() {
        libraryPanel.active = false
        libraryView.get().focusDefault()
    }

    // Command Center (Alt+Q) and anything else that runs a command by id.
    function runCommand(command) {
        const view = root.activeViewport
        const tab = reader.currentTab
        switch (command) {
        case "open": pdfDialog.open(); return
        case "addFolder": folderDialog.open(); return
        case "library": readerController.showLibrary(); return
        case "preferences": preferencesDialog.openPage(""); return
        case "skins": root.openBackstage("skins"); return
        case "about": aboutDialogLater.get().open(); return
        case "checkUpdates": updateDialogLater.get().checkNow(); return
        case "fullScreen": AppState.fullScreen = !AppState.fullScreen; return
        case "exit": root.close(); return
        case "closeAll": root.closeAllTabs(); return
        case "reopenTab": readerController.reopenClosed(); return
        case "pageGaps": preferences.pageGaps = !preferences.pageGaps; return
        case "rescan": readerController.showLibrary(); libraryController.rescan(); return
        case "shortcuts": shortcutsDialogLater.get().open(); return
        case "setDefault": atlasSystem.openDefaultAppsSettings(); return
        case "touchMode": preferences.touchMode = !preferences.touchMode; return
        case "mode:light": case "mode:dark": case "mode:system": preferences.themeMode = command.slice(5); return
        case "ribbon": preferences.ribbonCollapsed = !preferences.ribbonCollapsed; return
        case "status:0": case "status:1": case "status:2": preferences.statusBarMode = parseInt(command.slice(7)); return
        case "search": if (!root.inReader) { root.searchLibrary(); return }
        }
        if (command.indexOf("language:") === 0) { preferences.language = command.slice(9); return }
        if (!view || !tab) return
        if (command.indexOf("comment:") === 0) {
            const tool = parseInt(command.slice(8))
            if (root.activeViewport.tool !== tool) root.currentHub.useTool(tool) // asked for by name, it stays chosen
            return
        }
        switch (command) {
        case "bookmark": tab.addBookmarkHere(); return // its name is typed next
        case "bookmarksPanel": tab.openPanel("bookmarks"); break
        case "autoBookmarks": tab.openAutoBookmarks(); return
        case "pagesPanel": tab.openPanel("pages"); break
        case "commentsPanel": tab.openPanel("comments"); break
        case "formatPanel": tab.openRightPanel("format"); break
        case "importComments": root.currentHub.importComments(); return
        case "exportComments": root.currentHub.exportComments("all", false); return
        case "summarizeComments": root.currentHub.summarize(); return
        case "previousComment": reader.currentTab.stepComment(-1); return
        case "nextComment": reader.currentTab.stepComment(1); return
        case "exportHighlights": root.currentHub.exportComments("all", true); return
        case "showComments": root.currentHub.annotations.showAll = true; break
        case "hideComments": root.currentHub.annotations.showAll = false; break
        case "signaturesPanel": tab.openPanel("signatures"); break
        case "togglePanels": tab.togglePanels(); break
        case "find": tab.openFind(); return
        case "search": tab.openSearch(); return
        case "save": tab.save(); return
        case "saveAs": tab.saveAs(); return
        case "saveCopy": tab.saveCopy(false); return
        case "revert": if (tab.canRevert) readerDialogs.askRevert(tab); return
        case "saveFlat": tab.saveCopy(true); return
        case "exportBookmarks": tab.exportBookmarks(); return
        case "importBookmarks": tab.importBookmarks(); return
        case "cut": root.currentHub.annotations.cutSelected(); break
        case "paste": root.currentHub.paste(); break
        case "commentProperties": root.currentHub.askProperties(); return
        case "undo": root.currentHub.undo(); break
        case "redo": root.currentHub.redo(); break
        case "goToPage": tab.focusPageBox(); return
        case "firstPage": view.firstPage(); break
        case "lastPage": view.lastPage(); break
        case "nextPage": view.nextPage(); break
        case "previousPage": view.previousPage(); break
        case "previousView": view.goBack(); break
        case "nextView": view.goForward(); break
        case "singlePage": view.pageDisplay = 0; break
        case "continuous": view.pageDisplay = 1; break
        case "facing": view.pageDisplay = 2; break
        case "continuousFacing": view.pageDisplay = 3; break
        case "coverPage": view.coverPage = !view.coverPage; break
        case "reverseView": view.rightToLeft = !view.rightToLeft; break
        case "wordCount": readerDialogs.openWordCount(view); return
        case "copy": if (!root.currentHub.annotations.copySelected()) view.copySelection(); break
        case "selectAll": view.selectAll(); break
        case "selectAllPage": view.selectAllOnPage(); break
        case "textCursor": preferences.textCursor = !preferences.textCursor; break
        case "readingRuler": preferences.readingRuler = !preferences.readingRuler; break
        case "marqueeZoom": view.tool = ReaderViewport.MarqueeTool; break
        case "colors0": case "colors1": case "colors2": case "colors3": case "colors4": case "colors5": case "colors6": case "colors7":
            if (Theme.followsContrast) preferences.contrastPages = false
            preferences.readingColors = parseInt(command.slice(6)); break
        case "copyJoined": view.copySelection(true); break
        case "zoomIn": view.zoomStep(1); break
        case "zoomOut": view.zoomStep(-1); break
        case "zoomTo": readerDialogs.openZoomTo(view); return
        case "actualSize": view.actualSize(); break
        case "fitPage": view.fitMode = ReaderViewport.Page; break
        case "fitWidth": view.fitMode = ReaderViewport.Width; break
        case "fitHeight": view.fitMode = ReaderViewport.Height; break
        case "fitVisible": view.fitVisible(); break
        case "rotateClockwise": view.rotateView(1); break
        case "rotateCounterclockwise": view.rotateView(-1); break
        case "hand": view.tool = ReaderViewport.HandTool; break
        case "selectText": view.tool = ReaderViewport.SelectTool; break
        case "snapshot": view.tool = ReaderViewport.SnapshotTool; break
        case "readMode": AppState.readMode = !AppState.readMode; break
        case "autoScroll": view.toggleAutoScroll(); break
        case "closeTab": readerController.closeActive(); return
        }
        view.forceActiveFocus()
    }

    // ---- shortcuts (Foxit defaults, FOXIT_PARITY §4)
    // On an Arabic or Urdu keyboard the same keys type other signs; they work there too.
    function keys(sequence) { atlasSystem.keyboard; return atlasSystem.keys(sequence) }
    WindowKey { sequence: "Ctrl+O"; onActivated: pdfDialog.open() }
    WindowKey { sequence: "Ctrl+Shift+O"; onActivated: folderDialog.open() }
    WindowKey { sequence: "Ctrl+K"; onActivated: preferencesDialog.openPage("") }
    WindowKey { sequence: "Ctrl+F"; when: !root.inReader; onActivated: libraryView.get().searchField.forceActiveFocus() }
    // Reader text (N4.5, FOXIT_PARITY §4)
    WindowKey { sequence: "Ctrl+F"; when: root.activeViewport !== null; onActivated: reader.currentTab.openFind() }
    WindowKey { sequence: "Ctrl+Shift+F"; when: root.activeViewport !== null || !root.inReader; onActivated: root.runCommand("search") }
    WindowKey { sequence: "Ctrl+B"; when: root.activeViewport !== null; onActivated: reader.currentTab.addBookmarkHere() }
    // Undo/Redo: the open book's bookmark and comment edits (text fields keep their own).
    WindowKey { sequence: "Ctrl+Z"; when: root.currentHub !== null && root.currentHub.canUndo; onActivated: root.currentHub.undo() }
    WindowKey { sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; when: root.currentHistory !== null && root.currentHistory.canRedo; onActivated: root.currentHistory.redo() }
    // Comments. A text field takes the plain letters first, so typing never picks a tool.
    Instantiator {
        model: CommentTools.all.filter(t => t.keys.length > 0)
        delegate: WindowKey {
            required property var modelData
            sequences: root.keys(modelData.keys)
            when: root.currentHub !== null
            onActivated: root.currentHub.useTool(modelData.tool)
        }
    }
    WindowKey { sequences: root.keys("Shift+U"); when: root.currentHub !== null; onActivated: root.currentHub.useTool(CommentTools.nextOf(CommentTools.markTurn, root.activeViewport.tool, CommentTools.lastMark)) }
    WindowKey { sequences: root.keys("Shift+D"); when: root.currentHub !== null; onActivated: root.currentHub.useTool(CommentTools.nextOf(CommentTools.drawingTurn, root.activeViewport.tool, CommentTools.lastDrawing)) }
    WindowKey { sequences: root.keys("Shift+L"); when: root.currentHub !== null; onActivated: root.currentHub.nextColor() }
    WindowKey { sequences: root.keys("Shift+O"); when: root.currentHub !== null; onActivated: root.currentHub.editNote() }
    Instantiator {   // the ten colours of the Format panel
        model: CommentTools.colors.length
        delegate: WindowKey {
            required property int index
            sequence: "Shift+" + (index + 1) % 10
            when: root.currentHub !== null
            onActivated: root.currentHub.useColor(index)
        }
    }
    // The letters of other PDF programs, for readers who turn them on. Typing keeps its letters.
    Instantiator {
        model: CommentTools.all.filter(t => t.letter !== undefined)
               .concat([{ tool: ReaderViewport.HandTool, letter: "H" }, { tool: ReaderViewport.SelectTool, letter: "V" },
                       { tool: ReaderViewport.MarqueeTool, letter: "Z" }])
        delegate: WindowKey {
            required property var modelData
            sequences: root.keys(modelData.letter)
            when: root.currentHub !== null && preferences.singleKeys
            onActivated: root.currentHub.useTool(modelData.tool)
        }
    }
    WindowKey { sequences: root.keys("U"); when: root.currentHub !== null && preferences.singleKeys; onActivated: root.currentHub.useTool(CommentTools.lastMark) }
    WindowKey { sequences: root.keys("D"); when: root.currentHub !== null && preferences.singleKeys; onActivated: root.currentHub.useTool(CommentTools.lastDrawing) }
    WindowKey { sequence: "Ctrl+8"; when: root.currentHub !== null; onActivated: root.currentHub.annotations.showAll = true }
    WindowKey { sequence: "Ctrl+Shift+8"; when: root.currentHub !== null; onActivated: root.currentHub.annotations.showAll = false }
    WindowKey { sequence: "F8"; when: root.currentHub !== null; onActivated: reader.currentTab.stepComment(1) }
    WindowKey { sequence: "Shift+F8"; when: root.currentHub !== null; onActivated: reader.currentTab.stepComment(-1) }
    WindowKey { sequence: "Ctrl+L"; when: root.currentHub !== null; onActivated: root.currentHub.exportComments("all", false) }
    WindowKey { sequence: "Ctrl+I"; when: root.currentHub !== null; onActivated: root.currentHub.exportComments("all", true) }
    WindowKey { sequence: "Ctrl+S"; when: root.activeViewport !== null; onActivated: reader.currentTab.save() }
    WindowKey { sequence: "Ctrl+Shift+S"; when: root.activeViewport !== null; onActivated: reader.currentTab.saveAs() }
    WindowKey { sequences: root.keys("Alt+Q"); onActivated: { AppState.fullScreen = false; titleBar.openSearch() } }
    WindowKey { sequence: "F3"; when: root.activeViewport !== null; onActivated: reader.currentTab.findStep(true) }
    WindowKey { sequence: "Shift+F3"; when: root.activeViewport !== null; onActivated: reader.currentTab.findStep(false) }
    WindowKey { sequence: "Alt+3"; when: root.activeViewport !== null; onActivated: root.activeViewport.tool = ReaderViewport.HandTool }
    WindowKey { sequence: "Alt+5"; when: root.activeViewport !== null; onActivated: root.activeViewport.tool = ReaderViewport.MarqueeTool }
    WindowKey { sequence: "Alt+6"; when: root.activeViewport !== null; onActivated: root.activeViewport.tool = ReaderViewport.SelectTool }
    WindowKey { sequence: "Alt+7"; when: root.activeViewport !== null; onActivated: root.activeViewport.tool = ReaderViewport.SnapshotTool }
    WindowKey { sequence: "F7"; when: root.activeViewport !== null; onActivated: preferences.textCursor = !preferences.textCursor }
    WindowKey { sequence: "Ctrl+Shift+A"; when: root.activeViewport !== null; onActivated: root.activeViewport.clearSelection() }
    // Zoom works wherever the focus is (a panel, the ribbon), not only on the page.
    // Ctrl+Shift+Plus / Minus stay "rotate", as on the page itself.
    WindowKey { sequences: root.keys("Ctrl+=").concat("Ctrl+Num++"); when: root.activeViewport !== null; onActivated: root.activeViewport.zoomStep(1) }
    WindowKey { sequences: ["Ctrl+-", "Ctrl+Num+-"]; when: root.activeViewport !== null; onActivated: root.activeViewport.zoomStep(-1) }
    // The page's own keys, for when a panel or a button has the keyboard.
    readonly property bool besidePage: activeViewport !== null && !activeViewport.activeFocus
    WindowKey { sequences: root.keys("Ctrl+Shift+=").concat("Ctrl+Shift++"); when: root.activeViewport !== null; onActivated: root.activeViewport.rotateView(1) }
    WindowKey { sequences: ["Ctrl+Shift+-", "Ctrl+Shift+_"]; when: root.besidePage; onActivated: root.activeViewport.rotateView(-1) }
    WindowKey { sequence: "Ctrl+0"; when: root.besidePage; onActivated: root.activeViewport.fitMode = ReaderViewport.Page }
    WindowKey { sequence: "Ctrl+1"; when: root.besidePage; onActivated: root.activeViewport.actualSize() }
    WindowKey { sequence: "Ctrl+2"; when: root.besidePage; onActivated: root.activeViewport.fitMode = ReaderViewport.Width }
    WindowKey { sequence: "Ctrl+3"; when: root.besidePage; onActivated: root.activeViewport.fitVisible() }
    WindowKey { sequence: "Alt+Left"; when: root.besidePage; onActivated: root.activeViewport.goBack() }
    WindowKey { sequence: "Alt+Right"; when: root.besidePage; onActivated: root.activeViewport.goForward() }
    WindowKey { sequence: "Ctrl+A"; when: root.besidePage; onActivated: root.activeViewport.selectAll() }
    WindowKey { sequence: "Ctrl+C"; when: root.besidePage; onActivated: if (!root.currentHub.annotations.copySelected()) root.activeViewport.copySelection() }
    WindowKey { sequence: "Ctrl+X"; when: root.besidePage; onActivated: root.currentHub.annotations.cutSelected() }
    WindowKey { sequences: ["Ctrl+Shift+V", "Ctrl+Alt+V"]; when: root.activeViewport !== null; onActivated: root.currentHub.annotations.pasteInPlace(root.activeViewport.currentPage - 1) }
    WindowKey { sequence: "Ctrl+V"; when: root.besidePage; onActivated: root.currentHub.paste() }
    WindowKey { sequence: "Ctrl+Ins"; when: root.activeViewport !== null; onActivated: if (!root.currentHub.annotations.copySelected()) root.activeViewport.copySelection() }
    WindowKey { sequence: "Shift+Del"; when: root.activeViewport !== null; onActivated: root.currentHub.annotations.cutSelected() }
    WindowKey { sequence: "Shift+Ins"; when: root.activeViewport !== null; onActivated: root.currentHub.paste() }
    WindowKey { sequence: "Ctrl+M"; when: root.activeViewport !== null; onActivated: readerDialogs.openZoomTo(root.activeViewport) }
    WindowKey { sequence: "Ctrl+Shift+H"; when: root.activeViewport !== null; onActivated: root.activeViewport.toggleAutoScroll() }
    WindowKey { sequences: ["Ctrl+W", "Ctrl+F4"]; when: root.inReader; onActivated: readerController.closeActive() }
    WindowKey { sequence: "Ctrl+Shift+W"; when: readerController.hasSessions; onActivated: root.closeAllTabs() }
    WindowKey { sequence: "Ctrl+Shift+T"; when: readerController.canReopen; onActivated: readerController.reopenClosed() }
    WindowKey { sequence: "Ctrl+Q"; onActivated: root.close() }
    function nextTab(step) { if (preferences.recentTabOrder) readerController.recentTab(step); else reader.cycleTab(step) }
    WindowKey { sequence: "Ctrl+Tab"; when: readerController.hasSessions; onActivated: root.nextTab(1) }
    WindowKey { sequence: "Ctrl+Shift+Tab"; when: readerController.hasSessions; onActivated: root.nextTab(-1) }
    WindowKey { sequence: "Ctrl+Shift+Page Down"; when: readerController.hasSessions; onActivated: reader.cycleTab(1) }
    WindowKey { sequence: "Ctrl+Shift+Page Up"; when: readerController.hasSessions; onActivated: reader.cycleTab(-1) }
    WindowKey { sequence: "Ctrl+G"; when: root.inReader; onActivated: if (reader.currentTab) reader.currentTab.focusPageBox() }
    WindowKey { sequence: "Ctrl+H"; when: root.inReader; onActivated: AppState.readMode = !AppState.readMode }
    WindowKey { sequence: "Ctrl+F11"; onActivated: ribbon.togglePinned() }
    WindowKey { sequence: "F11"; onActivated: AppState.fullScreen = !AppState.fullScreen }
    WindowKey { sequence: "F1"; onActivated: shortcutsDialogLater.get().open() }
    WindowKey { sequence: "F4"; when: root.inReader; onActivated: if (reader.currentTab) reader.currentTab.togglePanels() }
    WindowKey { sequence: "Shift+F4"; when: root.activeViewport !== null; onActivated: reader.currentTab.toggleRightPanel() }
    WindowKey {
        sequence: "Esc"
        when: AppState.chromeHidden || backstage.visible || ribbon.peek || readerDialogs.notices.problemShown || ribbon.card.shown || titleBar.card.shown
            || root.activeViewport !== null && root.activeViewport.autoScrolling
        onActivated: {
            if (ribbon.card.shown || titleBar.card.shown) { ribbon.card.dismiss(); titleBar.card.dismiss(); return }
            if (readerDialogs.notices.problemShown) { readerDialogs.notices.closeProblem(); return }
            if (backstage.visible) { backstage.visible = false; return }
            if (ribbon.peek) { ribbon.commandRun(); return }
            // What is going on at the page ends first; the next Esc leaves the mode.
            if (root.activeViewport && (reader.currentTab.closeFind() || root.activeViewport.escape())) return
            AppState.readMode = false; AppState.fullScreen = false
        }
    }
    WindowKey { sequence: "F5"; onActivated: { if (root.inReader) root.enterPage(); else libraryController.rescan() } }
    // Known from every PDF program; saying so is better than a key that does nothing.
    WindowKey { sequence: "Ctrl+P"; when: root.inReader; onActivated: readerDialogs.showToast(I18n.t("later.print")) }
    WindowKey { sequence: "Ctrl+D"; when: root.inReader; onActivated: readerDialogs.showToast(I18n.t("later.properties")) }

    FolderDialog {
        id: folderDialog
        title: I18n.t("dialog.chooseFolder")
        onAccepted: libraryController.addRoot(selectedFolder)
    }
    FileDialog {
        id: pdfDialog
        title: I18n.t("dialog.openPdf")
        nameFilters: [I18n.t("dialog.pdfFilter") + " (*.pdf)", I18n.t("dialog.commentsFilter") + " (*.fdf *.xfdf *.atlas-comments.json)"]
        fileMode: FileDialog.OpenFiles
        onAccepted: readerController.openFiles(selectedFiles)
    }

    Connections {
        target: libraryController
        function onOperationError(key) {
            readerDialogs.showProblem(I18n.t(key))
        }
        function onFolderTaken(rootId, name, added) {
            if (added) readerDialogs.showToast(I18n.t("library.folderAdded", I18n.isolate(name)), I18n.t("action.undo"), () => libraryController.removeRoot(rootId))
            else readerDialogs.showToast(I18n.t("library.folderThere", I18n.isolate(name)))
        }
        function onPlaceMoved(from, to, oldPaths, newPaths) { preferences.movePlace(from, to, oldPaths, newPaths) }
    }

    Loader {
        id: preferencesDialog
        active: false
        property string requestedPage: "general"
        sourceComponent: PreferencesWindow { transientParent: root }
        property bool wanted: false
        function openPage(page) {
            requestedPage = page
            wanted = true
            if (item) item.openPage(page)
            else active = true
        }
        function prepare() { active = true } // the title bar's search looks through its settings
        onLoaded: {
            item.checkUpdatesRequested.connect(() => updateDialogLater.get().checkNow())
            if (wanted) item.openPage(requestedPage)
            else if (titleBar.commandCenter.active) Qt.callLater(titleBar.commandCenter.refresh)
        }
    }
    ReaderDialogs { id: readerDialogs; z: 50 }
    Binding { target: readerDialogs.notices; property: "busyText"; value: AppState.savesRunning === 0 ? "" : I18n.t(root.closeAfterSave ? "save.thenCloses" : "save.saving") }

    // Visual QA (--show): opens one surface after startup.
    function showSurface(what) {
        if (what === "library") readerController.showLibrary()
        else if (what.indexOf("library-folder-") === 0) { readerController.showLibrary(); libraryView.get().foldersQa(what === "library-folder-remove") }
        else if (what.indexOf("library-book-") === 0) { readerController.showLibrary(); libraryView.get().booksQa(what === "library-book-remove") }
        else if (what === "library-review") { readerController.showLibrary(); libraryView.get().reviewQa() }
        else if (what === "library-grid") { readerController.showLibrary(); preferences.libraryCards = true }
        else if (what === "backstage") root.openBackstage("open")
        else if (what === "skins") root.openBackstage("skins")
        else if (what.indexOf("preferences") === 0) {
            preferencesDialog.openPage(what.split(":")[1] || "general")
            if (what.split(":")[2]) preferencesDialog.item.setQuery(what.split(":")[2])
        }
        else if (what === "about") aboutDialogLater.get().open()
        else if (what === "shortcuts") shortcutsDialogLater.get().open()
        else if (what === "changed" && reader.currentTab) reader.currentTab.changedQa = true
        else if (what === "welcome") welcomeDialogLater.get().open()
        else if (what === "highcontrast") { Theme.qaHighContrast = true; preferences.navPanel = "bookmarks" }
        else if (what.indexOf("display:") === 0 && root.activeViewport) {
            const parts = what.split(":")
            root.activeViewport.pageDisplay = parseInt(parts[1])
            root.activeViewport.rightToLeft = parts[2] === "rtl"
            ribbon.currentTab = 4
        }
        else if (what.indexOf("paper:") === 0 && reader.currentTab) { // paper:<reading colors>:<comments action>
            const parts = what.split(":")
            preferences.readingColors = parseInt(parts[1])
            ribbon.currentTab = 3
            reader.currentTab.commentsQa(parts[2])
        }
        else if (what.indexOf("find:") === 0 && reader.currentTab) { reader.currentTab.openFind(); reader.currentTab.findBarRun(what.slice(5)) }
        else if (what.indexOf("search-open:") === 0 && reader.currentTab) { AppState.searchScope = "open"; reader.currentTab.openSearch(); reader.currentTab.searchRun(what.slice(12)) }
        else if (what.indexOf("search:") === 0 && reader.currentTab) { reader.currentTab.openSearch(); reader.currentTab.searchRun(what.slice(7)) }
        else if (what === "capability" && reader.currentTab) reader.currentTab.showCapability()
        else if (what === "bookmarks") preferences.navPanel = "bookmarks"
        else if (what.indexOf("bookmarks-") === 0 && reader.currentTab) reader.currentTab.bookmarksQa(what.slice(10))
        else if (what.indexOf("comments-") === 0 && reader.currentTab) { ribbon.currentTab = 3; reader.currentTab.commentsQa(what.slice(9)) }
        else if (what === "toast-button") readerDialogs.showToast(I18n.t("updates.updated", I18n.ltr(updates.currentVersion)), I18n.t("updates.whatsNew"), () => {})
        else if (what.indexOf("problem:") === 0) readerDialogs.showProblem(what.slice(8))
        else if (what.indexOf("command:") === 0) { titleBar.openSearch(); titleBar.commandCenter.setQuery(what.slice(8)) }
        else if (what === "different-book" && reader.currentTab) reader.currentTab.differentBookQa()
        else if (what === "signatures" || what === "pages") preferences.navPanel = what
        else if (what === "pages-zoom" && root.activeViewport) { preferences.navPanel = "pages"; root.activeViewport.zoom = 2 }
        else if (what === "read-mode" && reader.currentTab) { AppState.readMode = true; reader.currentTab.focusPageBox() }
        else if (what.indexOf("menu:") === 0) {
            const name = what.slice(5)
            if (name === "page" || name === "percent") { if (reader.currentTab) reader.currentTab.menuQa(name) }
            else ribbon.menuQa(name)
        }
        else if (what.indexOf("help:") === 0) ribbon.helpQa(...what.slice(5).split(",").map(Number))
        else if (what === "language-menu") titleBar.languageQa()
        else if (what === "autobookmarks" && reader.currentTab) { preferences.navPanel = "bookmarks"; reader.currentTab.openAutoBookmarks() }
        else if (what === "wordcount" && root.activeViewport) readerDialogs.openWordCount(root.activeViewport)
        else if (what === "zoomto" && root.activeViewport) readerDialogs.openZoomTo(root.activeViewport)
        else if (what === "unstored" && reader.currentTab) readerDialogs.askUnstored(reader.currentTab)
        else if (what === "closing" && reader.currentTab) readerDialogs.askSave(reader.currentTab)
        else if (what === "revert" && reader.currentTab) readerDialogs.askRevert(reader.currentTab)
        else if (what === "close-all") readerDialogs.askCloseAll(false)
        else if (what.indexOf("library-search:") === 0) { root.searchLibrary(); libraryPanel.item.focusField(what.slice(15)); libraryPanel.item.run() }
        else if (what === "gone" && reader.currentTab) reader.currentTab.goneQa = true
        else if (what === "thumb" && reader.currentTab) reader.currentTab.thumbQa = true
        else if (what === "autoscroll" && root.activeViewport) root.activeViewport.toggleAutoScroll()
        else if (what === "email") readerDialogs.confirmLink("mailto:reader@example.org")
        else if (what === "link") readerDialogs.confirmLink("https://example.org/atlas")
        else if (what === "selectall" && root.activeViewport) { root.activeViewport.goToPage(4); root.activeViewport.selectAllOnPage() }
        else if (what.indexOf("ribbon-") === 0) ribbon.currentTab = ({ home: 1, edit: 2, comment: 3, view: 4, accessibility: 5, help: 6 })[what.slice(7)] || 1
    }
    Timer {
        interval: 1500
        running: qaShow.length > 0
        onTriggered: {
            if (qaShow.indexOf("a11y:") !== 0) return root.showSurface(qaShow)
            // a11y:<surface>@<file>: what a screen reader reaches there goes into <file>.
            const at = qaShow.lastIndexOf("@")
            const surface = qaShow.slice(5, at)
            root.showSurface(surface)
            a11yTimer.file = qaShow.slice(at + 1)
            // Flows that run work first (auto-create, then the Save dialog) need longer.
            a11yTimer.interval = surface.indexOf("autocreate") >= 0 ? 3000 : 1200
            a11yTimer.start()
        }
    }
    Timer { // lets the opened surface finish drawing before the dump
        id: a11yTimer
        property string file: ""
        property bool waited: false
        interval: 800
        // Preferences is its own window: dump that window when it is open.
        onTriggered: {
            // A slow computer: the surface opens once the book's comments or bookmarks are read.
            if (reader.currentTab?.qaWaits) { waited = true; return start() }
            if (waited) { waited = false; return start() }
            console.info("ATLAS_A11Y_DUMP", qaAccessibility.write(
                preferencesDialog.item && preferencesDialog.item.visible ? preferencesDialog.item.contentItem : root.contentItem, file), file)
            Qt.exit(0)
        }
    }
    Later {
        id: aboutDialogLater
        AboutDialog { id: aboutDialog; onCheckUpdatesRequested: updateDialogLater.get().checkNow() }
    }
    Later {
        id: shortcutsDialogLater
        ShortcutsDialog { id: shortcutsDialog; commands: titleBar.commandCenter.commands }
    }
    Timer { // the drive may go, or another program may move the open file, while it is read
        interval: 5000
        repeat: true
        running: root.inReader && Qt.application.state === Qt.ApplicationActive
        onTriggered: if (reader.currentTab) reader.currentTab.lookAgain()
    }
    Connections { // coming back from another program, which may have changed the open file
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && reader.currentTab) reader.currentTab.lookAgain() }
    }
    // ADR-0011: first start, updates, and the default-reader state when the
    // user comes back from Windows Settings.
    Later {
        id: welcomeDialogLater
        WelcomeDialog {
            id: welcomeDialog
            onAddFolderRequested: folderDialog.open()
            onOpenRequested: pdfDialog.open()
        }
    }
    // How the last start ended: a book that ends Atlas is not opened again by itself.
    Component.onCompleted: {
        if (readerController.lastEnd === "atStart") readerDialogs.showProblem(I18n.t("start.booksLeftClosed"))
        else if (readerController.lastEnd === "early") readerDialogs.showToast(I18n.t("start.endedEarly"))
        else if (updates.justUpdated) readerDialogs.showToast(I18n.t("updates.updated", I18n.ltr(updates.currentVersion)), I18n.t("updates.whatsNew"), () => updates.openWhatsNew())
    }
    Later {
        id: updateDialogLater
        UpdateDialog { id: updateDialog }
    }
    Timer {
        interval: 700
        running: atlasShowWelcome
        onTriggered: welcomeDialogLater.get().open()
    }
    Connections {
        target: updates
        function onUpdateNoticed(version, ready) {
            readerDialogs.showToast(I18n.t(!ready ? "updates.foundNotice" : updates.installsOnClose ? "updates.readyOnClose" : "updates.ready", I18n.ltr(version)),
                                    I18n.t(ready ? "updates.restart" : "updates.open"), () => updateDialogLater.get().openNow())
        }
    }
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) atlasSystem.refresh() }
    }

    // PDFs, folders and files with comments or bookmarks, dropped from Explorer or a browser.
    DropArea {
        id: dropArea
        anchors.fill: parent
        z: 90
        keys: ["text/uri-list"]
        onEntered: (drag) => {
            if (!drag.hasUrls || !drag.urls.some(url => String(url).startsWith("file:"))) drag.accepted = false
            onlyNotes = drag.urls.every(url => /\.(fdf|xfdf|xml|atlas-(comments|bookmarks)\.json)$/i.test(String(url)))
        }
        onDropped: (drop) => { drop.accept(Qt.CopyAction); readerController.sortDropped(drop.urls) }
        // Known by their names: files with comments or bookmarks go into the open book.
        property bool onlyNotes: false
        readonly property bool notes: onlyNotes && root.inReader
        Rectangle {
            anchors.fill: parent
            visible: dropArea.containsDrag
            color: "transparent"
            border.width: 3
            border.color: Theme.focusRing
            Label {
                anchors.centerIn: parent
                padding: Theme.md
                text: I18n.t(dropArea.notes ? "drop.import" : "drop.open")
                color: Theme.ink
                font.pixelSize: Theme.fontHeading
                background: TipSurface {}
            }
        }
    }
    Connections {
        target: readerController
        function onCommentsWithoutBook(book) {
            readerDialogs.showProblem(book.length > 0 ? I18n.t("drop.bookNotFound", I18n.isolate(book)) : I18n.t("drop.needsBook"))
        }
        function onDroppedSorted(books, folders, comments, bookmarks, others) {
            const tab = root.inReader && reader.currentTab && reader.currentTab.ready ? reader.currentTab : null
            const notes = comments.concat(bookmarks)
            // The notes belong to the book in front, so they go in before another one comes.
            if (tab) {
                if (comments.length > 0) tab.commentHub.importFiles(comments)
                if (bookmarks.length > 0) tab.previewImport(readerController.fileUrl(bookmarks[0]))
            }
            for (const folder of folders) libraryController.addRoot(readerController.fileUrl(folder))
            if (folders.length > 0) readerController.showLibrary()
            for (const book of books) readerController.openLocalPath(book)
            if (books.length + folders.length > 0) backstage.visible = false
            if (notes.length > 0 && !tab) readerDialogs.showProblem(I18n.t("drop.needsBook"))
            else if (others > 0) readerDialogs.showProblem(I18n.t("drop.unknown"))
            if (tab && bookmarks.length > 1) readerDialogs.showToast(I18n.t("drop.oneBookmarks"))
        }
    }

    // Window border (Windows 11 draws its own, in our colour) and resize edges for the custom frame.
    // The corners reach further in, as Windows 11 rounds them off.
    Binding { target: atlasFrame; property: "borderColor"; value: Theme.windowFrame }
    Rectangle {
        anchors.fill: parent
        z: 100
        visible: root.customFrame && root.visibility !== Window.Maximized && !atlasFrame.drawsBorder
        color: "transparent"
        border.width: 1
        border.color: Theme.windowFrame
    }
    Repeater {
        model: root.customFrame && root.visibility !== Window.Maximized ? [
            { edges: Qt.LeftEdge, x: 0, y: 6, w: 5, h: -12, cursor: Qt.SizeHorCursor },
            { edges: Qt.RightEdge, x: -5, y: 6, w: 5, h: -12, cursor: Qt.SizeHorCursor },
            { edges: Qt.TopEdge, x: 6, y: 0, w: -12, h: 4, cursor: Qt.SizeVerCursor },
            { edges: Qt.BottomEdge, x: 6, y: -5, w: -12, h: 5, cursor: Qt.SizeVerCursor },
            { edges: Qt.LeftEdge | Qt.TopEdge, x: 0, y: 0, w: 10, h: 10, cursor: Qt.SizeFDiagCursor },
            { edges: Qt.RightEdge | Qt.BottomEdge, x: -10, y: -10, w: 10, h: 10, cursor: Qt.SizeFDiagCursor },
            { edges: Qt.RightEdge | Qt.TopEdge, x: -10, y: 0, w: 10, h: 10, cursor: Qt.SizeBDiagCursor },
            { edges: Qt.LeftEdge | Qt.BottomEdge, x: 0, y: -10, w: 10, h: 10, cursor: Qt.SizeBDiagCursor }
        ] : []
        delegate: MouseArea {
            required property var modelData
            z: 101
            x: modelData.x >= 0 ? modelData.x : root.width + modelData.x
            y: modelData.y >= 0 ? modelData.y : root.height + modelData.y
            width: modelData.w > 0 ? modelData.w : root.width + modelData.w
            height: modelData.h > 0 ? modelData.h : root.height + modelData.h
            cursorShape: modelData.cursor
            acceptedButtons: Qt.LeftButton
            onPressed: root.startSystemResize(modelData.edges)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TitleBar {
            id: titleBar
            Layout.fillWidth: true
            visible: !(AppState.fullScreen && root.inReader)
            customFrame: root.customFrame
            placeTitle: root.inReader && reader.currentTab ? reader.currentTab.title : ""
            onOpenPdfRequested: pdfDialog.open()
            canSave: root.currentBookmarks !== null && !!reader.currentTab && reader.currentTab.canSave
            onSaveRequested: if (reader.currentTab) reader.currentTab.save()
            canUndo: root.currentHistory !== null && root.currentHistory.canUndo
            canRedo: root.currentHistory !== null && root.currentHistory.canRedo
            undoStep: canUndo && root.currentHistory.undoKind ? I18n.t("step." + root.currentHistory.undoKind) : ""
            redoStep: canRedo && root.currentHistory.redoKind ? I18n.t("step." + root.currentHistory.redoKind) : ""
            onUndoRequested: root.currentHub.undo()
            onRedoRequested: root.currentHub.redo()
            hasDocument: root.activeViewport !== null
            whyNot: root.whyNot
            settingsFor: (words, most) => preferencesDialog.item ? preferencesDialog.item.settingsWith(words, most) : []
            bookmarks: root.currentBookmarks
            onUpdateRequested: updateDialogLater.get().openNow()
            onCommandRequested: (command) => root.runCommand(command)
            onBookRequested: (documentId, path) => libraryController.openFoundBook(documentId, path)
            onBookmarkRequested: (found) => { if (reader.currentTab) reader.currentTab.goToBookmark(found) }
            onTextRequested: (words) => { if (reader.currentTab) { reader.currentTab.openSearch(); reader.currentTab.searchRun(words) } }
        }
        // The title-bar search hands the keyboard back when it closes.
        Connections {
            target: titleBar.commandCenter
            function onOpening() { Qt.callLater(preferencesDialog.prepare) }
            function onSettingRequested(page, title) { preferencesDialog.openPage(page); preferencesDialog.item.setQuery(title) }
            function onFocusFallbackRequested() {
                if (root.activeViewport) root.activeViewport.forceActiveFocus()
                else libraryView.get().focusDefault()
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: ribbon.dockedHeight
            visible: !(AppState.fullScreen && root.inReader) // Read Mode keeps the row of tabs, as in Foxit
            z: 1 // shown for a moment, the commands lie over the page
            RibbonBar {
                id: ribbon
                width: parent.width
                height: implicitHeight
                viewport: root.activeViewport
                hub: root.currentHub
                reading: AppState.readMode && root.inReader
                backstageOpen: backstage.visible
                onFileRequested: {
                    if (backstage.visible) { backstage.visible = false; return }
                    root.openBackstage("open")
                    backstage.item.forceActiveFocus()
                }
                onAboutRequested: aboutDialogLater.get().open()
                onShortcutsRequested: shortcutsDialogLater.get().open()
                onCheckUpdatesRequested: updateDialogLater.get().checkNow()
                onPreferencesRequested: (page) => preferencesDialog.openPage(page)
                onFindRequested: if (reader.currentTab) reader.currentTab.openFind()
                onBookmarkRequested: if (reader.currentTab) reader.currentTab.addBookmarkHere()
                onAutoBookmarksRequested: if (reader.currentTab) { preferences.navPanel = "bookmarks"; reader.currentTab.openAutoBookmarks() }
                onSearchRequested: if (reader.currentTab) reader.currentTab.openSearch()
                onFlattenRequested: if (reader.currentTab) reader.currentTab.saveCopy(true)
                onZoomToRequested: if (root.activeViewport) readerDialogs.openZoomTo(root.activeViewport)
                onWordCountRequested: if (root.activeViewport) readerDialogs.openWordCount(root.activeViewport)
                onPageRequested: root.enterPage()
                onCurrentTabChanged: backstage.visible = false
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                enabled: !(backstage.item && backstage.item.covering)
                anchors.fill: parent
                spacing: 0

                Rectangle { // 7 px gap between ribbon and document tabs (Foxit)
                    Layout.fillWidth: true
                    Layout.preferredHeight: 7
                    visible: !(AppState.fullScreen && root.inReader)   // the Library keeps its way back
                    color: Theme.sunken
                }
                DocumentTabBar {
                    id: documentTabs
                    onOpenPdfRequested: pdfDialog.open()
                    onCloseAllRequested: root.closeAllTabs()
                    Layout.fillWidth: true
                    visible: !(AppState.fullScreen && root.inReader)
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    RowLayout {
                        anchors.fill: parent
                        visible: !root.inReader
                        spacing: 0
                        Later {
                            id: libraryView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            wanted: visible
                            LibraryView {
                                onAddFolderRequested: folderDialog.open()
                                onSearchBooksRequested: root.searchLibrary()
                                onProblemReported: (text) => readerDialogs.showProblem(text)
                            }
                        }
                        PanelSplitter {
                            visible: libraryPanel.active
                            Layout.fillHeight: true
                            trailing: true
                            name: I18n.t("panel.search")
                            narrowest: 260
                            widest: 560
                            panelWidth: preferences.rightPanelWidth
                            onMoved: (width) => preferences.rightPanelWidth = width
                            onToggled: root.closeLibrarySearch()
                        }
                        Loader {
                            id: libraryPanel
                            active: false
                            visible: active
                            Layout.preferredWidth: preferences.rightPanelWidth
                            Layout.fillHeight: true
                            sourceComponent: SearchPanel {
                                onToastRequested: (text) => readerDialogs.showToast(text)
                                onProblemReported: (text) => readerDialogs.showProblem(text)
                                onCloseRequested: root.closeLibrarySearch()
                            }
                        }
                    }
                    ReaderView {
                        id: reader
                        anchors.fill: parent
                        visible: root.inReader
                        onLinkConfirmRequested: (url) => readerDialogs.confirmLink(url)
                        onUnstoredCloseRequested: (tab) => readerDialogs.askUnstored(tab)
                        onSaveCloseRequested: (tab) => readerDialogs.askSave(tab)
                        onTabRemoved: (tab) => readerDialogs.forget(tab)
                        onToastRequested: (text) => readerDialogs.showToast(text)
                        onCommandRequested: (command) => root.runCommand(command)
                        onProblemReported: (text) => readerDialogs.showProblem(text)
                        onProblemSolved: (text) => readerDialogs.notices.solved(text)
                    }
                }
            }

            Later {
                id: backstage
                anchors.fill: parent
                visible: false
                z: 10
                Backstage {
                    onCloseRequested: backstage.visible = false
                    onPageRequested: root.enterPage()
                    onOpenFileRequested: { backstage.visible = false; pdfDialog.open() }
                    onOpenFolderRequested: (folder) => { backstage.visible = false; pdfDialog.currentFolder = readerController.fileUrl(folder); pdfDialog.open() }
                    onPreferencesRequested: { backstage.visible = false; preferencesDialog.openPage("") }
                    onCommandRequested: (command) => { backstage.visible = false; root.runCommand(command) }
                    onExitRequested: root.close()
                    onCloseAllRequested: root.closeAllTabs()
                    book: root.inReader ? reader.currentTab : null
                }
            }

            // Clicking outside a temporarily shown (collapsed) ribbon hides it.
            MouseArea {
                anchors.fill: parent
                visible: ribbon.peek
                z: 9
                onPressed: (mouse) => { ribbon.peek = false; mouse.accepted = false }
            }
        }
    }
}
