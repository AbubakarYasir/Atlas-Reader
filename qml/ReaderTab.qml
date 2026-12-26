import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts
import Atlas.Reader

// One open document: page viewport and Foxit-style status bar, plus the
// status view used while loading, for passwords and for errors (DESIGN.md §3).
Rectangle {
    id: tab

    required property int index
    required property string title
    required property string sourcePath
    required property string status
    required property int pageCount
    required property string detail
    required property string documentTitle
    required property var sessionId
    required property var capability     // N5.1 capability check (ReaderController)

    readonly property bool ready: status === "ready"
    property bool slow: false // it has been opening for a while
    onStatusChanged: slow = false
    property real fileSize: 0 // in bytes, asked for when the opening is slow
    Connections {
        target: readerController
        function onFileSizeKnown(path, bytes) { if (path === tab.sourcePath) tab.fileSize = bytes }
        function onLinkedPdfMissing(name) { if (tab.visible) tab.problemReported(I18n.t("link.missing", I18n.isolate(name))) }
    }
    readonly property alias viewport: view
    // The book prints its own page numbers (roman front matter, etc.).
    readonly property bool hasLabels: {
        const labels = view.pageLabels
        for (let i = 0; i < labels.length; ++i) if (labels[i] !== String(i + 1)) return true
        return false
    }
    function pageLabel(page) { return AppState.pageLabel(view, page) }

    color: ready ? Theme.readerBackdrop : Theme.canvas

    signal linkConfirmRequested(string url)
    signal toastRequested(string text)
    signal commandRequested(string command)   // one of the window's commands (Main.runCommand)
    signal problemReported(string text)
    signal problemSolved(string text)

    // Ctrl+G also works while the status bar is hidden: it shows until the page box is left.
    function focusPageBox() {
        if (AppState.chromeHidden) {
            miniTimer.restart()
            miniPage.edit()
            return
        }
        statusArea.asked = true
        pageBox.edit()
    }
    function noSuchPage(typed) { toastRequested(I18n.t("nav.noSuchPage", I18n.isolate(typed))) }

    // ---- N5.3 bookmarks: this book's overlay, attached once the outline is read
    BookmarkModel {
        id: bookmarkModel
        service: bookmarkService
    }
    readonly property alias bookmarks: bookmarkModel
    BookSearch {
        id: bookSearch
        view: view
        bookmarks: bookmarkModel
        comments: hub.comments
        onBookmarkChosen: (found) => tab.goToBookmark(found)
        onCommentChosen: (id) => view.selectAnnotation(id, true)
        onWrapped: (toStart) => tab.toastRequested(I18n.t(toStart ? "find.wrappedToStart" : "find.wrappedToEnd"))
    }
    // ---- N6.4 comments
    DocumentComments {
        id: hub
        view: view
        bookmarks: bookmarkModel
        sourcePath: tab.sourcePath
        documentTitle: tab.documentTitle
        pageLabels: tab.hasLabels ? view.pageLabels : []
        copyAllowed: view.copyAllowed
        overlay: overlay
        panel: commentsPanelLater.item
        onToastRequested: (text) => tab.toastRequested(text)
        onProblemReported: (text) => tab.problemReported(text)
        onPanelRequested: (name) => tab.openPanel(name)
        onFormatRequested: tab.openRightPanel("format")
    }
    readonly property alias commentHub: hub
    // Visual QA (--show comments-<action>)
    property string qaAction: ""        // asked for before the comments were read
    Connections {
        target: hub.annotations
        enabled: qaAction.length > 0
        function onStatusChanged() { if (hub.annotations.canEdit) { const action = qaAction; qaAction = ""; commentsQa(action) } }
    }
    Timer { // the panel dragged through every width: no card may keep its layout busy
        id: widthsQa
        interval: 15
        repeat: true
        property int width: 0
        onTriggered: { commentsPanelLater.Layout.preferredWidth = width; width += 4; if (width > 440) stop() }
    }
    function commentsQa(action) {
        if (!hub.annotations.canEdit) { qaAction = action; return }
        preferences.navPanel = "comments"
        const first = hub.annotations.firstEditable()
        if (action === "select" || action === "format" || action === "colors" || action === "note") view.selectAnnotation(first, true)
        if (action === "format") preferences.rightPanel = "format"
        else if (action === "colors") overlay.showColors()
        else if (action === "note") overlay.openNote(first)
        else if (action === "properties") { view.selectAnnotation(first, false); hub.askProperties() }
        else if (action === "text") { view.tool = ReaderViewport.SelectTool; view.selectAllOnPage() }
        else if (action === "flatten") saveCopy(true)
        else if (action === "notes") overlay.openAllNotes(hub.annotations.idsWithText())
        else if (action === "menu") hub.openMenu(first, view, 200, 60)
        else if (action === "signs") {
            for (const id of hub.annotations.selectPage(0) ? hub.annotations.selection : []) if (!CommentTools.isTyped(hub.annotations.info(id).kind)) hub.annotations.setContents(id, "یہاں کیا مراد ہے؟")
            view.selectAnnotation(first, false)
            view.forceActiveFocus()
            view.focusedAnnotation = first
        }
        else if (action === "typed") {
            preferences.setToolStyle("textbox", { align: "justify", spacing: 1.5, direction: "rtl", opacity: 0.6 })
            hub.addTyped("textbox", 0, Qt.rect(0.3, 0.3, 0.3, 0.05), Qt.point(0, 0), "یہ لمبی عبارت ہے جو ایک سطر میں پوری نہیں آتی اور اگلی سطر تک جاتی ہے، تاکہ دونوں کنارے دیکھے جا سکیں", 14)
            preferences.rightPanel = "format"
        }
        else if (action === "pipette") {
            view.tool = ReaderViewport.RectangleTool
            for (const own of ["#7a3e00", "#005f73", "#9b2226"]) preferences.addOwnColor(own)
            preferences.rightPanel = "format"
            formatPanelLater.get().pickFromPage()
        }
        else if (action === "follow") {
            view.selectAnnotation(first, true)
            overlay.openNote(first)
            Qt.callLater(() => view.contentY += 260)
        }
        else if (action === "icons") {
            hub.annotations.selectPage(0)
            view.selectAnnotation(hub.annotations.selection.find(id => hub.annotations.info(id).kind === "note"), false)
            preferences.rightPanel = "format"
        }
        else if (action === "arrange") {
            hub.annotations.selectPage(0)
            hub.annotations.choose(hub.annotations.selection.filter(id => { const about = hub.annotations.info(id); return about.editable && ["rectangle", "ellipse"].indexOf(about.kind) >= 0 }))
            preferences.rightPanel = "format"
        }
        else if (action === "corners") { view.tool = ReaderViewport.PolygonTool; view.cornersMenuRequested(200, 160) }
        else if (action === "filter") commentsPanelLater.get().openFilter()
        else if (action === "turned") {
            hub.addTyped("textbox", 0, Qt.rect(0.35, 0.3, 0.3, 0.05), Qt.point(0, 0), "گھمائے ہوئے الفاظ\nturned words", 14)
            view.turnSelection(-30)
        }
        else if (action === "styles") {
            view.tool = ReaderViewport.RectangleTool
            preferences.rightPanel = "format"
            for (const look of [{ color: "#ff0000", width: 3 }, { color: "#0000ff", fill: "#ffed00", width: 1.5 }, { color: "#33cc00", dash: "4 4", width: 3 }]) preferences.saveStyle("rectangle", look)
            preferences.nameSavedStyle("rectangle", 0, "حدیث")
        }
        else if (action === "color-names" || action === "name-color") {
            preferences.colorNames = { "#ffcc00": "proof", "#ff0000": "دوبارہ دیکھیں" }
            commentsPanelLater.get().sortBy(CommentsModel.ByColor)
            if (action === "name-color") commentsPanelLater.get().nameColor("#0000ff")
        }
        else if (action === "review" || action === "review-filter") {
            const all = hub.annotations.idsWithText()
            const set = (ids, status, ticked) => { hub.annotations.choose(ids); if (status) hub.annotations.setReviewStatus(status); if (ticked) hub.annotations.setCheckmark(true) }
            set(all.slice(2, 3), "rejected", false)
            set(all.slice(0, 2), "accepted", true)
            commentsPanelLater.get().sortBy(CommentsModel.ByStatus)
            if (action === "review-filter") commentsPanelLater.get().openFilter()
        }
        else if (action === "reply") commentsPanelLater.get().reply(first)
        else if (action === "summary") hub.summarize()
        else if (action === "widths") { commentsQa("talk"); widthsQa.start() }
        else if (action === "talk" || action === "history") {
            const id = hub.annotations.idsWithText()[0]
            const one = hub.annotations.reply(id, "متن میں اختلاف ہے")
            hub.annotations.reply(hub.annotations.reply(one, "Which copy? ".repeat(30)), "المخطوطة الأولى")
            hub.annotations.setReviewStatus("completed", one)
            hub.annotations.setCheckmark(true, one)
            hub.annotations.setDraft(id, "half a thought")
            view.selectAnnotation(id, true)
            if (action === "history") {
                hub.annotations.setReviewStatus("accepted")
                hub.annotations.setCheckmark(true)
                hub.askProperties()
            }
        }
        else if (action === "typing") { view.tool = ReaderViewport.TypewriterTool; overlay.typeNew("typewriter", 0, Qt.rect(0.4, 0.3, 0, 0), Qt.point(0, 0)) }
        else if (action === "textbox") { view.tool = ReaderViewport.TextboxTool; overlay.typeNew("textbox", 0, Qt.rect(0.3, 0.3, 0.3, 0.08), Qt.point(0, 0)) }
        else if (action === "callout") { view.tool = ReaderViewport.CalloutTool; overlay.typeNew("callout", 0, Qt.rect(0.5, 0.3, 0.3, 0.08), Qt.point(0.25, 0.42)) }
        else if (action.indexOf("tool:") === 0) { view.tool = parseInt(action.slice(5)); preferences.rightPanel = "format" }
    }
    Later {
        id: recoveryDialogLater
        MessageWindow {
            id: recoveryDialog
            warning: true
            title: I18n.t("recovery.title")
            text: I18n.t("recovery.explain")
            bodyWidth: 460
            onOpened: recoveryCancel.forceActiveFocus(Qt.TabFocusReason)
            extra: ColumnLayout {
                Layout.topMargin: Theme.xs
                spacing: Theme.sm
                AtlasButton { text: I18n.t("recovery.keep"); onClicked: { recoveryDialog.close(); bookmarkModel.resolveRecovery("keep") } }
                AtlasButton { text: I18n.t("recovery.restore"); onClicked: { recoveryDialog.close(); bookmarkModel.resolveRecovery("restore") } }
                AtlasButton { text: I18n.t("recovery.show"); onClicked: { if (!bookmarkModel.showBackups()) tab.problemReported(I18n.t("recovery.noBackups")) } }
            }
            AtlasButton { id: recoveryCancel; text: I18n.t("prefs.cancel"); onClicked: recoveryDialog.close() }
        }
    }
    Connections {
        target: bookmarkModel
        function onRecoveryResolved(result) {
            tab.toastRequested(tab.recoveryMessage(result))
        }
    }
    Later {
        id: differentBookLater
        DifferentBookDialog {
            id: differentBook
            fileName: tab.sourcePath.split(/[\\/]/).pop()
            onAnswered: (answer) => bookmarkModel.answerDifferentBook(answer)
        }
    }
    Connections {
        target: bookmarkModel
        function onStatusChanged() {
            if (bookmarkModel.statusReason === "differentBook" && tab.visible) differentBookLater.get().open()
        }
    }
    function recoveryMessage(result) {
        if (result === "kept" || result === "restored") return I18n.t("bookmarks.readOnly.recoveredReopen")
        const known = ["busy", "backupMissing", "notSafe", "copyFailed", "replaceFailed", "noJournal"]
        return I18n.t("recovery.failed." + (known.indexOf(result) >= 0 ? result : "other"))
    }
    // The current bookmark follows the top of the view within the page, so
    // a chapter starting mid-page lights up once it reaches the top.
    function trackPosition() {
        const loc = view.viewLocation()
        if (loc.page !== undefined) bookmarkModel.setPosition(loc.page, loc.fy !== undefined ? loc.fy : 0)
    }
    Timer { id: positionTimer; interval: 120; onTriggered: tab.trackPosition() }
    Connections {
        target: view
        function onScrollChanged() { if (!positionTimer.running) positionTimer.start() }
        function onLayoutChanged() { positionTimer.restart() }
    }
    // A book opened on its own is remembered when its bookmarks open: show it
    // in the library lists ("Recently opened", "All books") straight away.
    Connections {
        target: bookmarkModel
        function onStatusChanged() {
            if (bookmarkModel.status !== "loading") libraryController.refresh()
            tab.showWantedHit()
            if (tab.qaBookmarks.length > 0) { const action = tab.qaBookmarks; tab.qaBookmarks = ""; tab.bookmarksQa(action) }
        }
    }
    Connections { target: hub.annotations; function onStatusChanged() { tab.showWantedHit() } }
    // ---- N5.4 Save into the PDF (Ctrl+S, Quick Access Save, ADR-0009)
    property bool saveAsked: false          // the preview was shown for this book
    property bool saveRemovesHidden: false
    property bool copyRemovesHidden: false  // the answer given for a copy says nothing about the book itself
    // The answer about bookmarks deleted in Atlas holds for exactly the ones it
    // was given for; deleting another PDF bookmark asks again.
    property string answeredHidden: ""
    readonly property bool hiddenToAnswer: bookmarkModel.hiddenKey.length > 0 && bookmarkModel.hiddenKey !== answeredHidden
    readonly property bool canSave: !saveRunning && (bookmarkModel.unsavedCount > 0 || hiddenToAnswer || hub.annotations.unsavedCount > 0)
    readonly property bool canRevert: !saveRunning && bookmarkModel.editable && (unsaved || bookmarkModel.hiddenCount > 0)
    readonly property bool unsaved: bookmarkModel.unsavedCount > 0 || hub.annotations.unsavedCount > 0
    onUnsavedChanged: readerController.setUnsaved(tab.sessionId, unsaved)
    // Closing the tab or Atlas waits for a running save; after a failed one it stays.
    property bool saveOk: true
    readonly property bool saveRunning: bookmarkModel.saving || hub.annotations.status === "saving"
    // The last changes could not be stored on this PC; they are only in memory.
    readonly property bool unstored: hub.annotations.notStored || bookmarkModel.notStored
    // Closing asks whether to save, when the PDF can take it.
    property bool replaced: false // Save As opened its new file; what was not saved stays with this one
    readonly property bool asksToSave: !replaced && preferences.askBeforeClose && !readerController.sessionEnding && unsaved && bookmarkModel.editable && hub.annotations.conflictCount === 0
        && !!capability && capability.checked === true && !fileGone && !changedOutside
        && (bookmarkModel.unsavedCount === 0 || capability.canEmbedOutline === true)
        && (hub.annotations.unsavedCount === 0 || capability.canEmbedAnnotations === true)
    readonly property bool heldOpen: asksToSave || saveRunning || unstored || hub.annotations.storing || bookmarkModel.storing
    property bool closeAsked: false
    onSaveRunningChanged: {
        AppState.savesRunning += saveRunning ? 1 : -1
        if (saveRunning) saveOk = false
        else askAboutUnstored()
    }
    onUnstoredChanged: askAboutUnstored()
    onHeldOpenChanged: {
        if (heldOpen) {
            if (!saveRunning) saveOk = true
            readerController.holdOpen(tab.sessionId)
        } else {
            letGo.restart()
        }
    }
    Timer { id: letGo; interval: 0; onTriggered: tab.release() } // it ends with the tab, unlike Qt.callLater
    function release() {
        if (heldOpen) return
        closeAsked = false
        readerController.letClose(tab.sessionId, tab.saveOk)
    }
    // Closing was asked for, and storing the last changes turned out to fail.
    function askAboutUnstored() {
        if (closeAsked && unstored && !saveRunning) unstoredCloseRequested(tab)
    }
    function retryStore() { hub.annotations.retryStore(); bookmarkModel.retryStore() }
    signal unstoredCloseRequested(var tab)
    signal saveCloseRequested(var tab)
    // The question before closing was the question before saving. What was deleted stays in the PDF.
    function saveToClose() {
        save(true)
        return saveRunning
    }
    Connections {
        target: readerController
        function onCloseWaiting(id) {
            if (id !== tab.sessionId) return
            tab.closeAsked = true
            if (tab.asksToSave && !tab.unstored && !tab.saveRunning) tab.saveCloseRequested(tab)
            else tab.askAboutUnstored()
        }
        function onCloseCancelled() { tab.closeAsked = false }
        function onStartPageAsked(id) { if (id === tab.sessionId && tab.restored) tab.goToStartPage() }
    }
    property string qaSave: ""              // visual QA: save after Auto Create ("ask" or "confirm")
    Later {
        id: saveDialogLater
        SaveBookmarksDialog {
            id: saveDialog
            bookmarks: bookmarkModel
            comments: hub.annotations
            onAccepted: (removeHidden, mode) => {
                if (mode !== "save") {
                    tab.copyRemovesHidden = removeHidden
                    tab.chooseCopy(mode === "flatten")
                    return
                }
                tab.saveRemovesHidden = removeHidden
                tab.answeredHidden = bookmarkModel.hiddenKey
                // Only deleted bookmarks were waiting, and they stay in the PDF.
                if (saveDialog.nothingToWrite) tab.saveAsked = true
                else tab.runSave(removeHidden)
            }
        }
    }
    function saveMessage(reason) {
        const messages = {
            nothingToSave: I18n.t("save.nothing"),
            resolveFirst: I18n.t("save.reason.conflict"),
            changedOutside: I18n.t("save.reason.changed"),
            changedDuringSave: I18n.t("save.reason.changed"),
            notPermitted: I18n.t("save.reason.notPermitted"),
            sameFile: I18n.t("save.reason.sameFile"),
            diskFull: I18n.t("save.reason.diskFull"),
            folderReadOnly: I18n.t("save.reason.locked"),
            replaceFailed: I18n.t("save.reason.locked"),
            qpdfUnavailable: I18n.t("save.reason.engine"),
            replaceUnverified: I18n.t("save.reason.restored"),
            recoveryRequired: I18n.t("save.reason.recoveryRequired"),
            overlayChanged: I18n.t("save.reason.edited"),
            annotationMismatch: I18n.t("save.reason.comments"),
            pdfUnread: I18n.t("save.reason.comments"),
            notStored: I18n.t("comment.refused.notStored"),
            nothingToFlatten: I18n.t("save.reason.noComments")
        }
        return messages[reason] || I18n.t("save.reason.unsafe")
    }
    // Why there is no save now. It goes when a save works.
    function saveRefused(text) {
        if (saveProblem.length > 0) problemSolved(saveProblem)
        saveProblem = text
        problemReported(text)
    }
    function save(closing) {
        if (!tab.ready || tab.saveRunning) return
        if (!bookmarkModel.editable) {
            tab.saveRefused(bookmarksPanelLater.get().readOnlyMessage())
            return
        }
        hub.annotations.finishDrawing()
        overlay.finishWriting()
        const preview = bookmarkModel.savePreview(tab.saveRemovesHidden && !tab.hiddenToAnswer)
        const counts = hub.annotations.saveCounts()
        const commentWork = counts.added + counts.changed + counts.removed > 0
        const bookmarkWork = !preview.refusal || tab.hiddenToAnswer
        if (preview.refusal && (preview.refusal !== "nothingToSave" || !(commentWork || bookmarkWork))) {
            if (preview.refusal === "nothingToSave") tab.toastRequested(tab.saveMessage(preview.refusal))
            else tab.saveRefused(tab.saveMessage(preview.refusal))
            return
        }
        if (hub.annotations.conflictCount > 0) {
            tab.saveRefused(tab.saveMessage("resolveFirst"))
            return
        }
        const can = tab.capability
        if (can && can.checked && ((bookmarkWork && !can.canEmbedOutline) || (commentWork && !can.canEmbedAnnotations))) {
            // A damaged or unchecked PDF gets its own reason; "protected, signed,
            // read-only or in use" would be untrue for it.
            const reasons = can.reasons || []
            const own = ["malformed", "unreadable", "notInspected"].find(r => reasons.indexOf(r) >= 0)
            tab.saveRefused(own ? I18n.t("capability.reason." + own) + " " + I18n.t("capability.local")
                                : I18n.t("save.reason.notPermitted"))
            return
        }
        if (closing) tab.runSave(false)
        else if ((!tab.saveAsked && preferences.askBeforeSave) || tab.hiddenToAnswer) saveDialogLater.get().ask("save")
        else tab.runSave(tab.saveRemovesHidden)
    }
    // Save a Copy (Ctrl+Shift+S): bookmarks and comments into a new PDF; works for
    // read-only, in-use, signed and certified books too. Flattened, the comments
    // become part of the new PDF's pages.
    FileDialog {
        id: locateDialog
        currentFolder: readerController.fileUrl(tab.sourcePath.replace(/[\\/][^\\/]*$/, "")) // where the file was
        title: I18n.t("reader.locateTitle")
        nameFilters: [I18n.t("dialog.pdfFilter") + " (*.pdf)"]
        onAccepted: {
            const row = tab.index
            preferences.movePosition(tab.sourcePath, readerController.localPath(selectedFile))
            readerController.openLocalFile(selectedFile)
            readerController.closeAt(row)
        }
    }
    FileDialog {
        id: copyDialog
        property bool flatten: false
        title: I18n.t(flatten ? "save.flatTitle" : tab.savingAs ? "save.asTitle" : "save.copyTitle")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "pdf"
        nameFilters: [I18n.t("dialog.pdfFilter") + " (*.pdf)"]
        onAccepted: {
            if (tab.savingAs && readerController.localPath(selectedFile).toLowerCase() === tab.sourcePath.replace(/\\/g, "/").toLowerCase()) tab.save(false)
            else bookmarkModel.saveCopy(selectedFile, tab.copyRemovesHidden, hub.annotations, flatten)
        }
    }
    // Save As: a new PDF, which takes the place of the open book. The book itself stays as it is.
    property bool savingAs: false
    function saveAs() { saveCopy(false, true) }
    function revert() {
        overlay.finishWriting(true)
        hub.annotations.finishDrawing()
        if (hub.history.backToPdf()) tab.toastRequested(I18n.t("save.reverted"))
    }
    function saveCopy(flatten, asBook) {
        if (!tab.ready || tab.saveRunning) return
        tab.savingAs = asBook === true
        if (bookmarkModel.status !== "editable") {
            tab.problemReported(bookmarksPanelLater.get().readOnlyMessage())
            return
        }
        hub.annotations.finishDrawing()
        overlay.finishWriting()
        if (flatten && hub.annotations.count === 0) tab.toastRequested(tab.saveMessage("nothingToFlatten"))
        else if (flatten) saveDialogLater.get().ask("flatten")
        else if (tab.hiddenToAnswer) saveDialogLater.get().ask(tab.savingAs ? "as" : "copy")
        else {
            tab.copyRemovesHidden = tab.saveRemovesHidden
            tab.chooseCopy(false)
        }
    }
    function chooseCopy(flatten) {
        copyDialog.flatten = flatten
        const folder = tab.sourcePath.replace(/[\\/][^\\/]*$/, "")
        const name = tab.sourcePath.split(/[\\/]/).pop().replace(/\.pdf$/i, "")
        copyDialog.currentFolder = readerController.fileUrl(folder)
        copyDialog.selectedFile = readerController.fileUrl(folder + "/" + name + (tab.savingAs ? "" : I18n.t(flatten ? "save.flatSuffix" : "save.copySuffix")) + ".pdf")
        copyDialog.open()
    }
    Connections {
        target: bookmarkModel
        function onCopySaved(ok, reason, path) {
            const name = path.split(/[\\/]/).pop()
            tab.savedAs(ok, reason, I18n.t(tab.savingAs ? "save.asDone" : "save.copyDone", I18n.isolate(name)))
            if (!ok || !tab.savingAs) return
            const row = tab.index
            tab.replaced = true
            readerController.openLocalPathAt(path, view.currentPage)
            readerController.closeAt(row)
        }
    }
    property string saveProblem: ""
    function savedAs(ok, reason, done) {
        saveOk = ok
        if (!ok && closeAsked) readerController.cancelClose() // it stays, to say why
        if (!ok) {
            saveRefused(saveMessage(reason))
            return
        }
        if (saveProblem.length > 0) problemSolved(saveProblem)
        saveProblem = ""
        toastRequested(done)
    }
    function runSave(removeHidden) {
        tab.saveAsked = true
        tab.saveRemovesHidden = removeHidden
        bookmarkModel.save(removeHidden, hub.annotations)
    }
    Connections {
        target: bookmarkModel
        function onSaveFinished(ok, reason, pdfChanged, added, changed, removed) {
            if (pdfChanged) readerController.acceptSavedFile(tab.sourcePath)
            tab.savedAs(ok, reason, I18n.t("save.done"))
        }
    }

    // Export / Import Bookmarks (N5.5; panel options, Command Center).
    // Read when a dialog opens: a binding on the row number alone kept the old
    // title after a rename ("Page 1" for a bookmark just named).
    function selectedBookmarkTitle() {
        const row = bookmarksPanelLater.get().currentRow
        const data = row >= 0 ? bookmarkModel.get(row) : null
        return data && data.title !== undefined ? data.title : ""
    }
    function bookmarkFolder() { return tab.sourcePath.replace(/[\\/][^\\/]*$/, "") }
    Later {
        id: exportDialogLater
        ExportBookmarksDialog {
            id: exportDialog
            hasLocal: bookmarkModel.unsavedCount > 0
            onAccepted: (format, scope) => {
                exportFile.format = format
                exportFile.scope = scope
                exportFile.row = bookmarksPanelLater.get().currentRow
                const name = tab.sourcePath.split(/[\\/]/).pop().replace(/\.pdf$/i, "")
                const suffix = format === "markdown" ? ".md" : format === "csv" ? ".csv" : format === "foxit" ? ".xml" : ".atlas-bookmarks.json"
                exportFile.currentFolder = readerController.fileUrl(tab.bookmarkFolder())
                exportFile.selectedFile = readerController.fileUrl(tab.bookmarkFolder() + "/" + name + suffix)
                exportFile.open()
            }
        }
    }
    FileDialog {
        id: exportFile
        property string format: "json"
        property string scope: "all"
        property int row: -1
        title: I18n.t("exchange.exportTitle")
        fileMode: FileDialog.SaveFile
        nameFilters: format === "markdown" ? [I18n.t("exchange.filterMarkdown") + " (*.md)"]
                   : format === "csv" ? [I18n.t("exchange.filterCsv") + " (*.csv)"]
                   : format === "foxit" ? [I18n.t("exchange.filterFoxit") + " (*.xml)"]
                   : [I18n.t("exchange.filterJson") + " (*.atlas-bookmarks.json *.json)"]
        onAccepted: {
            bookmarkModel.exportAsync(selectedFile, format, scope, row, {
                title: tab.documentTitle,
                pageCount: view.pageCount,
                pageLabels: tab.hasLabels ? view.pageLabels : []
            })
        }
    }
    function exportBookmarks(chosen) {
        if (!tab.ready) return
        if (bookmarkModel.totalCount === 0) {
            tab.toastRequested(I18n.t("exchange.error.nothing"))
            return
        }
        exportDialogLater.get().selectedTitle = tab.selectedBookmarkTitle()
        exportDialogLater.get().selectedCount = bookmarkModel.get(bookmarksPanelLater.get().currentRow).chosen ? bookmarkModel.chosenCount : 1
        exportDialogLater.get().ask(chosen === true)
    }
    FileDialog {
        id: importFile
        title: I18n.t("exchange.importTitle")
        fileMode: FileDialog.OpenFile
        nameFilters: [I18n.t("exchange.filterAll") + " (*.atlas-bookmarks.json *.json *.xml)",
                      I18n.t("exchange.filterJson") + " (*.atlas-bookmarks.json *.json)",
                      I18n.t("exchange.filterFoxit") + " (*.xml)"]
        onAccepted: tab.previewImport(selectedFile)
    }
    function previewImport(file) { bookmarkModel.readImportAsync(file) }
    Connections {
        target: bookmarkModel
        function onImportRead(info) {
            if (info.ok) { importDialogLater.get().selectedTitle = tab.selectedBookmarkTitle(); importDialogLater.get().ask(info) }
            else tab.problemReported(I18n.t("exchange.error." + info.error))
        }
        function onExportFinished(error, target) {
            const file = String(target).split(/[\\/]/).pop()
            if (error.length === 0) tab.toastRequested(I18n.t("exchange.exported", decodeURIComponent(file)))
            else tab.problemReported(I18n.t("exchange.error." + error))
        }
        function onImportApplied(row) {
            if (row >= 0) {
                bookmarksPanelLater.get().select(row)
                tab.toastRequested(I18n.t("exchange.imported"))
            }
        }
    }
    Popup {
        id: exchangeProgress
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, parent.width - Theme.xl * 2)
        padding: Theme.xl
        modal: true
        focus: true
        visible: bookmarkModel.exchanging
        closePolicy: Popup.NoAutoClose
        background: TipSurface { radius: Theme.radiusSurface }
        contentItem: ColumnLayout {
            focus: true
            spacing: Theme.md
            Accessible.role: Accessible.Dialog
            Accessible.name: I18n.t("exchange.working")
            Label {
                Layout.fillWidth: true
                text: I18n.t("exchange.working")
                wrapMode: Text.Wrap
                color: Theme.ink
                font.family: I18n.uiFamily
                font.pixelSize: Theme.fontBody
            }
            AtlasSpinner { Layout.alignment: Qt.AlignHCenter; busy: bookmarkModel.exchanging }
            AtlasButton {
                Layout.alignment: Qt.AlignRight
                text: I18n.t("prefs.cancel")
                focus: true
                onClicked: bookmarkModel.cancelExchange()
                Keys.onEscapePressed: bookmarkModel.cancelExchange()
            }
        }
    }
    Later {
        id: importDialogLater
        ImportBookmarksDialog {
            id: importDialog
            hasBookmarks: bookmarkModel.totalCount > 0
            onAccepted: (mode) => {
                tab.openPanel("bookmarks")
                bookmarkModel.applyImportAsync(mode, bookmarksPanelLater.get().currentRow)
            }
        }
    }
    function importBookmarks() {
        if (!tab.ready) return
        if (!bookmarkModel.editable) {
            tab.problemReported(bookmarksPanelLater.get().readOnlyMessage())
            return
        }
        importFile.currentFolder = readerController.fileUrl(tab.bookmarkFolder())
        importFile.open()
    }

    // Auto Create Bookmarks (panel options, Command Center).
    Later {
        id: autoBookmarksLater
        AutoBookmarksDialog {
            id: autoBookmarks
            view: tab.viewport
            bookmarks: bookmarkModel
            pageLabel: (page) => tab.pageLabel(page)
            onCreated: (count) => {
                preferences.navPanel = "bookmarks"
                tab.toastRequested(I18n.t("autoBookmarks.done", count))
                if (tab.qaSave === "ask") Qt.callLater(tab.save)
                else if (tab.qaSave === "confirm") Qt.callLater(() => tab.runSave(false))
                tab.qaSave = ""
            }
        }
    }
    function openAutoBookmarks() {
        if (!tab.ready) return
        if (!bookmarkModel.editable) {
            tab.problemReported(bookmarksPanelLater.get().readOnlyMessage())
            return
        }
        autoBookmarksLater.get().start()
    }
    // Command Center → bookmark: go there and show it in the panel.
    function goToBookmark(found) {
        if (!tab.ready) return
        const row = bookmarkModel.reveal(found.nodeId)
        if (row < 0) return // deleted since it was found
        if (preferences.navPanel === "bookmarks") bookmarksPanelLater.get().select(row)
        bookmarksPanelLater.get().go(row) // a page, a web address, another book ...
        view.forceActiveFocus()
    }
    function attachBookmarks() {
        if (view.textReady && tab.sourcePath.length > 0) bookmarkModel.attach(tab.sourcePath, view.outline, view.pageCount)
        tab.showWantedHit()
        tab.showWantedPlace()
    }
    Connections {
        target: view
        function onTextInfoChanged() { tab.attachBookmarks() }
    }
    // Visual QA (--show different-book)
    function differentBookQa() { differentBookLater.get().open() }
    // Visual QA (--show menu:page, menu:percent)
    function menuQa(name) {
        if (name === "percent") percentMenuLater.get().popup(tab, tab.width - 260, 40)
        else pageMenuLater.get().popup(tab, tab.width / 2, 20)
    }
    // Visual QA (--show bookmarks-find:<text>, bookmarks-menu, bookmarks-options, bookmarks-add, bookmarks-expand)
    property string qaBookmarks: "" // asked for before the bookmarks were read
    readonly property bool qaWaits: qaAction.length > 0 || qaBookmarks.length > 0
    function bookmarksQa(action) {
        preferences.navPanel = "bookmarks"
        if (!["editable", "readOnly"].includes(bookmarkModel.status)) { qaBookmarks = action; return }
        if (action.indexOf("find:") === 0) bookmarkModel.filter = action.slice(5)
        else if (action === "expand") bookmarkModel.expandAll()
        else if (action.indexOf("select:") === 0) { bookmarkModel.expandAll(); bookmarksPanelLater.get().select(parseInt(action.slice(7))); bookmarksPanelLater.get().focusTree() }
        else if (action === "perf" && !tab.qaPerfRunning) { tab.qaPerfRunning = true; tab.qaPanelPerf(0) }
        else if (action === "menu") { bookmarkModel.expandAll(); bookmarksPanelLater.get().openMenu(1, 40, 60, null) }
        else if (action === "options") bookmarksPanelLater.get().openMenu(-1, 40, 60, null)
        else if (action === "add") bookmarksPanelLater.get().addHere(false)
        else if (action === "properties") bookmarksPanelLater.get().askProperties(0)
        else if (action === "looks" || action === "several") {
            bookmarkModel.expandAll()
            bookmarksPanelLater.get().focusTree()
            bookmarkModel.choose(0, "only")
            bookmarkModel.setLook(0, { bold: true, color: "#c00000" })
            bookmarkModel.setLook(1, { italic: true, color: "#ffff00" })
            bookmarkModel.cut(2)
            bookmarkModel.choose(1, "range")
            if (action === "several") bookmarksPanelLater.get().openMenu(1, 40, 60, null)
        } else if (action === "several-properties") { bookmarksQa("looks"); bookmarksPanelLater.get().askProperties(0) }
        else if (action === "look-properties") { bookmarksQa("looks"); bookmarkModel.choose(0, "only"); bookmarksPanelLater.get().askProperties(0) }
        else if (action === "autocreate") { autoBookmarksLater.get().qaCreate = true; openAutoBookmarks() }
        else if (action === "save") save()
        else if (action === "export") exportBookmarks()
        else if (action === "recovery" && bookmarkModel.statusReason === "recoveryRequired") recoveryDialogLater.get().open()
        else if (action.indexOf("import:") === 0) { preferences.navPanel = "bookmarks"; previewImport("file://" + action.slice(7)) }
        else if (action.indexOf("autocreate-save") === 0) {
            tab.qaSave = action === "autocreate-save-confirm" ? "confirm" : "ask"
            autoBookmarksLater.get().qaCreate = true
            openAutoBookmarks()
        }
    }
    // QA (--show bookmarks-perf): time from a panel action to the next drawn
    // frame, 20 rounds each of expand all, collapse all and jump to the last
    // bookmark. Printed as "ATLAS_PERF panel.<action> p50/p95/max".
    property var qaPerfSamples: ({ expand: [], collapse: [], jump: [] })
    property bool qaPerfRunning: false
    function qaPanelPerf(round) {
        const actions = ["expand", "collapse", "jump"]
        const action = actions[round % 3]
        if (round >= 60) {
            for (const name of actions) {
                const values = qaPerfSamples[name].slice().sort(function(a, b) { return a - b })
                console.info("ATLAS_PERF panel." + name + " n=" + values.length + " p50=" + values[Math.floor(values.length / 2)]
                             + " p95=" + values[Math.ceil(values.length * 0.95) - 1] + " max=" + values[values.length - 1]
                             + " rows=" + bookmarkModel.rowCount() + " total=" + bookmarkModel.totalCount)
            }
            return
        }
        const win = tab.Window.window
        const start = Date.now()
        const done = function() {
            win.frameSwapped.disconnect(done)
            tab.qaPerfSamples[action].push(Date.now() - start)
            Qt.callLater(function() { tab.qaPanelPerf(round + 1) })
        }
        win.frameSwapped.connect(done)
        if (action === "expand") bookmarkModel.expandAll()
        else if (action === "collapse") { bookmarkModel.collapseAll(); bookmarksPanelLater.get().select(0) }
        else bookmarksPanelLater.get().select(bookmarkModel.reveal(bookmarkModel.lastNodeIdForQa()))
        win.requestUpdate()
    }
    // Ctrl+B / Bookmark buttons: open the panel and add a bookmark for this view.
    function addBookmarkHere() {
        if (!tab.ready) return
        openPanel("bookmarks")
        bookmarksPanelLater.get().addHere(false)
    }
    function showCapability() { if (capabilityChip.visible) capabilityPopup.open() }
    // Coming back to a tab re-checks the file (it may have changed outside Atlas).
    onVisibleChanged: {
        lookAgain()
        if (!visible && autoBookmarksLater.item) autoBookmarksLater.item.close() // it is about the book in view
    }
    function lookAgain() { if (visible && ready && preferences.recheckOnReturn) readerController.lookAgain(index) }
    // Another program changed the file. Comments and bookmarks are kept by Atlas, so reading it again loses nothing.
    property bool changedQa: false // visual QA (--show changed)
    property bool keepOld: false   // the reader closed the message
    readonly property bool changedOutside: ready && (changedQa || !!capability && capability.checked === true && capability.state === "changed")
    onChangedOutsideChanged: keepOld = false
    property bool goneQa: false    // visual QA (--show gone)
    property bool thumbQa: false   // visual QA (--show thumb)
    readonly property bool fileGone: ready && (goneQa || !!capability && capability.gone === true)
    function reload() {
        view.forceActiveFocus() // a note being typed is finished first
        savePosition()
        restored = false
        readerController.retryAt(index)
    }
    // The first opening of a book: shown as the book asks, until the reader changes something.
    property bool asksView: false
    onCapabilityChanged: takeBookView()
    function takeBookView() {
        if (!asksView || !view.textReady || !capability || !capability.checked) return
        asksView = false
        const wanted = capability.opening || {}
        const untouched = view.currentPage === 1 && !view.canGoBack
        if (wanted.panel !== undefined && preferences.openingPanel === 0 && preferences.navPanel === ""
            && (wanted.panel !== "bookmarks" || view.outline.length > 0)) preferences.navPanel = wanted.panel
        if (wanted.rightToLeft !== undefined) view.rightToLeft = wanted.rightToLeft
        if (wanted.display !== undefined && view.pageDisplay === defaultDisplay()) {
            view.coverPage = wanted.coverPage
            view.pageDisplay = wanted.display
        }
        if (untouched && view.openingPlace.page !== undefined) view.openAt(view.openingPlace)
    }
    // Automatic: wide pages, such as slides, one at a time, and others in a column.
    function defaultDisplay() {
        if (preferences.defaultPageDisplay !== 4) return preferences.defaultPageDisplay
        const first = view.pageSizePoints(1)
        return view.pageCount > 1 && first.width > first.height ? 0 : 1
    }
    // For screen readers: where the page and the zoom came to rest.
    property double shownAt: 0
    property string toSay: ""
    function say(text) {
        if (!tab.visible || Date.now() - shownAt < 2500) return // the opening itself is no change
        toSay = text
        sayTimer.restart()
    }
    Timer { id: sayTimer; interval: 700; onTriggered: if (tab.visible) view.Accessible.announce(tab.toSay, Accessible.Polite) }
    function findStep(forward) {
        if (findBar.visible) findBar.step(forward)
        else if (bookSearch.found === 0) findBar.again() // the bar was closed, or nothing was looked for yet
        else bookSearch.step(forward ? 1 : -1)
    }
    // Where a link leads, in words: for the tip, the menu and screen readers.
    function linkName(link) {
        if (link.fx !== undefined) return I18n.t("link.goTo", I18n.isolate(tab.pageLabel(link.page + 1)))
        if (link.kind === "uri") return I18n.ltr(link.target.replace(/^mailto:/i, ""))
        if (link.kind === "file") {
            const name = I18n.isolate(link.target.split(/[\\/]/).pop())
            return link.page >= 0 ? I18n.t("link.openFileAt", name, link.page + 1) : I18n.t("link.openFile", name)
        }
        return I18n.t(link.kind === "named" ? namedLinks[link.target] || "link.notOpened" : "link.notOpened")
    }
    readonly property var namedLinks: ({
        NextPage: "nav.nextPage", PrevPage: "nav.previousPage", FirstPage: "nav.firstPage", LastPage: "nav.lastPage",
        GoBack: "nav.previousView", GoForward: "nav.nextView", GoToPage: "nav.goToPage", Find: "find.title",
        FullScreen: "cmd.fullScreen", FitPage: "zoom.fitPage", FitWidth: "zoom.fitWidth", ActualSize: "zoom.actualSize"
    })
    // A link or bookmark, looked at first by checkedLink() or BookmarkModel.actionOf().
    function follow(action) {
        switch (action.kind) {
        case "place": view.goToPlace(action); return
        case "uri": tab.linkConfirmRequested(action.target); return
        case "pdf": readerController.openLinkedPdf(action.target, action.page); return
        case "blocked": tab.problemReported(action.target.length > 0 ? I18n.t("link.blockedTarget", I18n.ltr(action.target)) : I18n.t("link.blockedKind")); return
        }
        switch (action.target) {
        case "NextPage": view.nextPage(); break
        case "PrevPage": view.previousPage(); break
        case "FirstPage": view.firstPage(); break
        case "LastPage": view.lastPage(); break
        case "GoBack": view.goBack(); break
        case "GoForward": view.goForward(); break
        case "GoToPage": tab.focusPageBox(); break
        case "Find": tab.openFind(); break
        case "FullScreen": AppState.fullScreen = true; break
        case "FitPage": view.fitMode = ReaderViewport.Page; break
        case "FitWidth": view.fitMode = ReaderViewport.Width; break
        case "ActualSize": view.actualSize(); break
        }
    }
    function openFind() {
        if (searchPanelLater.visible) { searchPanelLater.get().focusField(view.selectedText); return }
        findBar.open(view.selectedText.length < 80 ? view.selectedText : "")
    }
    function stepComment(by) { commentsPanelLater.get().step(by) } // in the order of the panel, shown or not
    // The parts F6 goes through.
    function parts() {
        return [rail, signaturesPanelLater.item, pagesPanelLater.item, bookmarksPanelLater.item, commentsPanelLater.item, view, findBar,
                searchPanelLater.item, formatPanelLater.item, statusArea].filter(part => part !== null)
    }
    readonly property var openNavPanel: ({ signatures: signaturesPanelLater.item, pages: pagesPanelLater.item,
                                         bookmarks: bookmarksPanelLater.item, comments: commentsPanelLater.item })[navPanel] || rail
    function closeFind() {
        if (!findBar.visible) return false
        findBar.close()
        return true
    }
    // Shows a panel that is asked for: from Read mode and Full screen, and in a narrow window
    // in place of the one at the other side.
    function openPanel(name) {
        AppState.readMode = false // the panel stands beside the page
        AppState.fullScreen = false
        if (narrow) preferences.rightPanel = ""
        preferences.navPanel = name
    }
    function openRightPanel(name) {
        AppState.readMode = false
        AppState.fullScreen = false
        preferences.rightPanel = name
    }
    function togglePanels() {
        if (navPanel === "" || AppState.chromeHidden) openPanel(preferences.navPanel || AppState.lastPanel)
        else preferences.navPanel = ""
    }
    function toggleRightPanel() {
        if (preferences.rightPanel !== "" && !AppState.chromeHidden) { preferences.rightPanel = ""; view.forceActiveFocus() }
        else if (AppState.lastRightPanel === "search") openSearch()
        else openRightPanel(AppState.lastRightPanel)
    }
    function openSearch() {
        findBar.visible = false
        openRightPanel("search")
        searchPanelLater.get().focusField(view.selectedText.length < 80 ? view.selectedText : (view.searchQuery || ""))
    }
    // Visual QA (--show find:/search:)
    function findBarRun(text) { findBar.open(text); findBar.run() }
    function searchRun(text) { searchPanelLater.get().focusField(text); searchPanelLater.get().run() }
    function closeSearch() { preferences.rightPanel = ""; view.forceActiveFocus() }

    // ---- per-book reading position (Preferences → Documents / History)
    property bool restored: false
    // The page to return to once the layout for the restored zoom is ready:
    // changing the fit lays the pages out again and scrolls to the top, so a
    // jump made before that is lost (books opened on page 1).
    property int pendingPage: -1
    // A narrow window has room for one panel. Search and Format stand in for the panel
    // at the other side, which comes back when they close.
    readonly property bool narrow: width < 900
    readonly property string navPanel: narrow && preferences.rightPanel !== "" ? "" : preferences.navPanel
    Connections {
        target: preferences
        function onRightPanelChanged() { if (preferences.rightPanel !== "") AppState.lastRightPanel = preferences.rightPanel }
        function onNavPanelChanged() {
            if (preferences.navPanel !== "") AppState.lastPanel = preferences.navPanel
            if (tab.visible && tab.narrow && preferences.navPanel !== "") preferences.rightPanel = ""
        }
    }
    property var pendingPlace: ({ down: 0, across: 0 })   // the part of that page that was at the top
    function restorePosition() {
        if (restored || view.pageCount <= 0) return
        restored = true
        const saved = preferences.positionFor(tab.sourcePath)
        if (saved.page !== undefined) {
            view.pageDisplay = saved.display
            view.rotateView(saved.turns || 0)
            view.coverPage = saved.coverPage === true
            view.rightToLeft = saved.rightToLeft !== undefined ? saved.rightToLeft
                                                               : preferences.defaultReadingDirection === 1
            if (saved.fit === 1) view.fitMode = ReaderViewport.Width
            else if (saved.fit === 2) view.fitMode = ReaderViewport.Page
            else if (saved.fit === 3) view.fitMode = ReaderViewport.Height
            else view.zoom = saved.zoom
            pendingPage = Math.max(1, Math.min(view.pageCount, saved.page))   // one-based, like currentPage
            pendingPlace = { down: saved.down || 0, across: saved.across || 0 }
            view.showPage(pendingPage)
            Qt.callLater(tab.finishRestore)
        } else {
            view.pageDisplay = defaultDisplay()
            view.rightToLeft = preferences.defaultReadingDirection === 1
            if (preferences.defaultZoom === 1) view.fitMode = ReaderViewport.Page
            else if (preferences.defaultZoom === 2) view.actualSize()
            else if (preferences.defaultZoom === 3) view.fitMode = ReaderViewport.Height
            else if (preferences.defaultZoom === 4) view.zoom = preferences.defaultZoomPercent / 100
            else view.fitMode = ReaderViewport.Width
            if (preferences.openingPanel > 0) preferences.navPanel = ["", "bookmarks", "pages", "comments"][preferences.openingPanel - 1]
            asksView = preferences.bookView
            takeBookView()
        }
        shownAt = Date.now()
        goToStartPage()
    }
    // A result found in several books, for this one.
    property var wantedHit: null
    Connections {
        target: AppState
        function onBookHitChanged() {
            const hit = AppState.bookHit
            const same = (a, b) => a.replace(/\\/g, "/").toLowerCase() === b.replace(/\\/g, "/").toLowerCase()
            if (!hit || !tab.visible || !same(hit.path, tab.sourcePath)) return
            tab.wantedHit = hit
            tab.showWantedHit()
        }
    }
    function showWantedHit() {
        if (!wantedHit || !view.textReady) return
        if (wantedHit.source) {
            if (["", "none", "loading"].indexOf(wantedHit.source === "bookmark" ? bookmarkModel.status : hub.annotations.status) >= 0) return
            if (wantedHit.source === "bookmark") goToBookmark(wantedHit)
            else view.selectAnnotation(hub.annotations.info(wantedHit.id).talk || wantedHit.id, true)
            wantedHit = null
            return
        }
        view.findAt(wantedHit.query, wantedHit.flags, wantedHit.page, wantedHit.nth)
        wantedHit = null
    }
    property var wantedPlace: null
    function showWantedPlace() {
        if (!wantedPlace || !view.textReady) return
        const place = wantedPlace
        wantedPlace = null
        if (place.label !== undefined && !view.goToLabel(place.label)) noSuchPage(place.label)
        if (place.words !== undefined) findBarRun(place.words)
    }
    // The place a bookmark in another book, a link or the command line named.
    function goToStartPage() {
        const start = readerController.takeStart(tab.sessionId)
        if (start.label !== undefined || start.words !== undefined) {
            wantedPlace = start // the names of the pages come with the text
            showWantedPlace()
        }
        if (start.comments !== undefined) hub.importFiles(start.comments)
        if (start.page === undefined) return
        pendingPage = Math.min(view.pageCount, start.page + 1)
        pendingPlace = { down: 0, across: 0 }
        view.showPage(pendingPage)
        Qt.callLater(tab.finishRestore)
    }
    function finishRestore() {
        if (pendingPage < 0) return
        view.showPage(pendingPage, pendingPlace.down, pendingPlace.across)
        // Side by side, the page shown can be the other one of its spread. Either
        // way this was the last try: waiting for more kept the book from being saved.
        pendingPage = -1
    }
    function savePosition() {
        if (!restored || pendingPage >= 0 || view.pageCount <= 0) return
        const fit = [ReaderViewport.None, ReaderViewport.Width, ReaderViewport.Page, ReaderViewport.Height].indexOf(view.fitMode)
        const at = view.placeInPage()
        preferences.savePosition(tab.sourcePath, view.currentPage, view.zoom, fit, view.pageDisplay, view.rightToLeft, view.coverPage, at.down, at.across, view.rotation / 90, view.pageCount)
    }
    Timer { id: saveTimer; interval: 1200; onTriggered: tab.savePosition() }
    Connections {
        target: view
        function onLayoutChanged() { tab.restorePosition(); if (tab.pendingPage >= 0) Qt.callLater(tab.finishRestore) }
        function onScrollChanged() { if (tab.restored) saveTimer.restart() }
        function onZoomChanged() {
            if (!tab.restored) return
            saveTimer.restart()
            tab.say(I18n.t("zoom.percent", Math.round(view.zoom * 100)))
        }
        function onCurrentPageChanged() { if (tab.restored) tab.say(I18n.t("nav.pageOf", I18n.isolate(tab.pageLabel(view.currentPage)), view.pageCount)) }
        function onPageDisplayChanged() { if (tab.restored) saveTimer.restart() }
        function onLinkRequested(action) { tab.follow(readerController.checkedLink(action, tab.sourcePath)) }
        function onSearchWrapped(toStart) { tab.toastRequested(I18n.t(toStart ? "find.wrappedToStart" : "find.wrappedToEnd")) }
        function onCopyRefused() {
            if (tab.capability && tab.capability.checked) tab.problemReported(I18n.t("toast.copyNotAllowed"))
            else tab.toastRequested(I18n.t("toast.copyChecking"))
        }
        function onCaretModeChanged() {
            if (!tab.visible) return
            tab.toastRequested(I18n.t(view.caretMode ? "toast.textCursorOn" : "toast.textCursorOff"))
            if (view.caretMode) view.forceActiveFocus()
        }
        function onBookCopying() { tab.toastRequested(I18n.t("toast.bookCopying")) }
        function onBookCopied() { tab.toastRequested(I18n.t("toast.bookCopied")) }
        function onSnapshotFailed() { tab.toastRequested(I18n.t("toast.snapshotFailed")) }
        function onSnapshotCopied() { tab.toastRequested(I18n.t("toast.snapshotCopied")) }
        function onContextMenuRequested(x, y) {
            pageMenuLater.get().link = view.hoveredLink
            pageMenuLater.get().at = Qt.point(x, y)
            pageMenuLater.get().popup(view, x, y)
        }
    }
    Component.onDestruction: savePosition()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: tab.ready

        // ---- navigation rail and panel (Foxit navigation pane, F4)
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                id: rail
                Layout.preferredWidth: Theme.railWidth
                Layout.fillHeight: true
                visible: !AppState.chromeHidden
                color: Theme.rail
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.chromeLine }
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: railMenuLater.get().popup() }
                HoldTap { onHeld: railMenuLater.get().popup() }
                Later {
                    id: railMenuLater
                    PanelsMenu { id: railMenu }
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 18
                    spacing: 8
                    // Up and Down go to the next button and open its panel.
                    Keys.onUpPressed: railButtons.step(-1)
                    Keys.onDownPressed: railButtons.step(1)
                    Repeater {
                        id: railButtons
                        function step(by) {
                            for (let i = 0; i < count; ++i) {
                                if (!itemAt(i).activeFocus) continue
                                const next = itemAt((i + by + count) % count)
                                next.forceActiveFocus(Qt.TabFocusReason)
                                if (!next.on) next.clicked()
                                return
                            }
                        }
                        model: [
                            { panel: "bookmarks", icon: "bookmark", key: "panel.bookmarks" },
                            { panel: "pages", icon: "document_copy", key: "panel.pages" },
                            { panel: "comments", icon: "comment_multiple", key: "panel.comments" },
                            { panel: "signatures", icon: "signature", key: "panel.signatures" }
                        ]
                        delegate: AtlasIconButton {
                            required property var modelData
                            implicitWidth: Theme.railWidth - 6
                            implicitHeight: Theme.railWidth - 6
                            iconSize: 20
                            cornerRadius: Theme.radiusSmall
                            iconName: modelData.icon
                            text: I18n.t(modelData.key)
                            choice: true
                            on: tab.navPanel === modelData.panel
                            onClicked: {
                                const open = tab.navPanel === modelData.panel
                                if (tab.narrow) preferences.rightPanel = ""
                                preferences.navPanel = open ? "" : modelData.panel
                            }
                        }
                    }
                }
            }

            Later {
                id: signaturesPanelLater
                Layout.preferredWidth: preferences.navPanelWidth
                Layout.fillHeight: true
                visible: tab.navPanel === "signatures" && !AppState.chromeHidden
                wanted: visible
                SignaturesPanel {
                    view: tab.viewport
                    capability: tab.capability
                }
            }
            Later {
                id: pagesPanelLater
                Layout.preferredWidth: preferences.navPanelWidth
                Layout.fillHeight: true
                visible: tab.navPanel === "pages" && !AppState.chromeHidden
                wanted: visible
                PagesPanel {
                    view: tab.viewport
                    sessionId: tab.sessionId
                    bookmarks: bookmarkModel
                }
            }
            Later {
                id: bookmarksPanelLater
                Layout.preferredWidth: preferences.navPanelWidth
                Layout.fillHeight: true
                visible: tab.navPanel === "bookmarks" && !AppState.chromeHidden
                wanted: visible
                BookmarksPanel {
                    view: tab.viewport
                    bookmarks: bookmarkModel
                    onToastRequested: (text) => tab.toastRequested(text)
                    onProblemReported: (text) => tab.problemReported(text)
                    onFollowRequested: (action) => tab.follow(action)
                    onAutoCreateRequested: tab.openAutoBookmarks()
                    onExportRequested: (chosen) => tab.exportBookmarks(chosen)
                    onImportRequested: tab.importBookmarks()
                    onRecoveryRequested: recoveryDialogLater.get().open()
                    onDifferentBookRequested: differentBookLater.get().open()
                }
            }
            Later {
                id: commentsPanelLater
                Layout.preferredWidth: preferences.navPanelWidth
                Layout.fillHeight: true
                visible: tab.navPanel === "comments" && !AppState.chromeHidden
                wanted: visible
                CommentsPanel {
                    view: tab.viewport
                    annotations: hub.annotations
                    comments: hub.comments
                    pageLabel: (page) => tab.pageLabel(page)
                    onMenuRequested: (id, from, x, y) => hub.openMenu(id, from, x, y)
                    onExportRequested: (scope) => hub.exportComments(scope, false)
                    onImportRequested: hub.importComments()
                    held: hub.held
                    onDifferentBookRequested: differentBookLater.get().open()
                    onRecoveryRequested: recoveryDialogLater.get().open()
                }
            }
            PanelSplitter {
                visible: !AppState.chromeHidden
                Layout.fillHeight: true
                open: tab.navPanel !== ""
                name: I18n.t("panel.navigation")
                panelWidth: preferences.navPanelWidth
                onMoved: (width) => preferences.navPanelWidth = width
                onToggled: tab.togglePanels()
            }


            // ---- document pane
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ReaderViewport {
                    id: view
                    anchors.fill: parent
                    controller: readerController
                    sessionId: tab.sessionId
                    active: tab.visible && tab.ready
                    // The PDF's own permission; unknown (not checked yet) does not block reading.
                    copyAllowed: !!tab.capability && tab.capability.checked === true && tab.capability.canCopyText === true
                    annotations: hub.annotations
                    ownColors: [Theme.pagePaper, Theme.pageInk]
                    pageGap: preferences.pageGaps ? 12 : 0
                    readingColors: Theme.pageColors
                    pageColor: Theme.readingPaper[Theme.pageColors]
                    pageShadowColor: Theme.pageShadow
                    PagePinch { view: view }
                    glides: !Theme.reducedMotion
                    handSelectsText: preferences.handSelectsText
                    toolPicture: CommentTools.marksText(view.tool) || view.tool === ReaderViewport.InsertTextTool ? Theme.icon(CommentTools.entry(view.tool).icon) : ""
                    webAddresses: preferences.webAddresses
                    printedNumbers: preferences.printedNumbers
                    lockSideways: preferences.scrollLock && AppState.lockSideways
                    lockUpDown: preferences.scrollLock && AppState.lockUpDown
                    onTextInfoChanged: tab.takeBookView()
                    HoldTap { // what a right click opens; a drawing finger draws
                        enabled: view.tool <= ReaderViewport.SelectTool || view.tool === ReaderViewport.SelectAnnotationTool
                        onHeld: (point) => view.askForMenu(point.x, point.y)
                    }
                    keepZoom: preferences.keepZoom
                    snapshotDpi: preferences.snapshotDpi
                    highlightAllHits: preferences.searchHighlightAll
                    caretMode: preferences.textCursor
                    onCaretPassed: (text) => Accessible.announce(text)
                    onFocusedLinkChanged: if (focusedLink.rects !== undefined) Accessible.announce(tab.linkName(focusedLink))
                    onFocusedAnnotationChanged: if (focusedAnnotation.length > 0) Accessible.announce(overlay.commentTip(hub.annotations.info(focusedAnnotation)))
                    focus: tab.visible
                    Keys.onTabPressed: event => {
                        if (AppState.chromeHidden && !miniBar.shown) {
                            miniTimer.restart()
                            miniFirst.forceActiveFocus(Qt.TabFocusReason)
                        } else event.accepted = false
                    }
                    // Screen readers hear the page position, then the page's text (C04).
                    Accessible.role: Accessible.Document
                    Accessible.name: I18n.t("reader.pagesA11y", view.currentPage, view.pageCount)
                    // Tab goes through the links and comments of a page; the one it is at comes first.
                    readonly property string a11yHelp: focusedLink.rects !== undefined ? tab.linkName(focusedLink)
                                                      : focusedAnnotation.length > 0 ? overlay.commentTip(hub.annotations.info(focusedAnnotation)) : ""
                    Accessible.description: a11yHelp.length > 0 ? a11yHelp : view.textReady && !view.hasText ? I18n.t("find.noText") : view.pageText
                }

                AnnotationOverlay {
                    id: overlay
                    anchors.fill: parent
                    view: view
                    annotations: hub.annotations
                    sourcePath: tab.sourcePath
                    onMenuRequested: (id, from, x, y) => hub.openMenu(id, from, x, y)
                    onMarkRequested: (tool, color, write) => hub.mark(tool, color, write)
                    onTyped: (tool, page, box, tip, text, points) => hub.addTyped(tool, page, box, tip, text, points)
                    onCopyTextRequested: hub.copyMarkedText(hub.annotations.selection[0])
                    onFormatRequested: tab.openRightPanel("format")
                }

                ReadingRuler {
                    anchors.fill: parent
                    visible: preferences.readingRuler && tab.ready
                    view: view
                }

                // ---- where the link under the pointer, or reached with Tab, leads
                Item {
                    id: linkTip
                    readonly property bool byKey: view.focusedLink.rects !== undefined && view.activeFocus
                    readonly property var link: byKey ? view.focusedLink : view.hoveredLink
                    readonly property rect place: { view.contentX; view.contentY; view.zoom; return byKey ? view.focusedLinkPlace : view.hoveredLinkPlace }
                    x: place.x; y: place.y; width: place.width; height: place.height
                    AtlasToolTip {
                        visible: linkTip.link.rects !== undefined && !(pageMenuLater.item && pageMenuLater.item.visible)
                        text: visible ? tab.linkName(linkTip.link) : ""
                        contentItem.LayoutMirroring.enabled: false
                    }
                }

                AtlasScrollBar {
                    id: vbar
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    orientation: Qt.Vertical
                    Accessible.name: I18n.t("panel.scrollVertical")
                    policy: view.contentHeight > view.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                    size: view.contentHeight > 0 ? view.height / view.contentHeight : 1
                    position: view.contentHeight > 0 ? view.contentY / view.contentHeight : 0
                    onPositionChanged: if (pressed) view.contentY = position * view.contentHeight
                    turn: (screens) => view.scrollByPages(screens)
                }
                TipSurface { // where the thumb is being dragged to
                    visible: vbar.pressed || tab.thumbQa
                    anchors.right: vbar.left
                    anchors.rightMargin: Theme.sm
                    y: Math.max(Theme.xs, Math.min(parent.height - height - Theme.xs, vbar.height * (vbar.visualPosition + vbar.visualSize / 2) - height / 2))
                    width: thumbPage.implicitWidth + Theme.md * 2
                    height: thumbPage.implicitHeight + Theme.xs * 2
                    Label {
                        id: thumbPage
                        anchors.centerIn: parent
                        text: I18n.t("nav.pageOf", I18n.isolate(tab.pageLabel(view.currentPage)), view.pageCount)
                        color: Theme.ink
                    }
                }
                AtlasScrollBar {
                    anchors.left: parent.left
                    anchors.right: vbar.left
                    anchors.bottom: parent.bottom
                    orientation: Qt.Horizontal
                    Accessible.name: I18n.t("panel.scrollHorizontal")
                    policy: view.contentWidth > view.width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                    size: view.contentWidth > 0 ? view.width / view.contentWidth : 1
                    position: view.contentWidth > 0 ? view.contentX / view.contentWidth : 0
                    onPositionChanged: if (pressed) view.contentX = position * view.contentWidth
                    turn: (screens) => view.contentX += screens * view.width * 0.9
                }

                AtlasSpinner {
                    anchors.centerIn: parent
                    busy: view.loading
                    Accessible.name: I18n.t("reader.state.loading")
                }
                Label {
                    anchors.centerIn: parent
                    width: Math.min(520, parent.width - 48)
                    visible: view.errorKey.length > 0
                    text: I18n.t(view.errorKey === "tooLarge" ? "reader.state.tooLarge" : view.errorKey === "noMemory" ? "reader.state.noMemory" : "reader.renderError")
                    color: Theme.ink
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                }

                // ---- the page being read could not be drawn
                Label {
                    anchors.centerIn: parent
                    width: Math.min(360, parent.width - 2 * Theme.xl)
                    visible: view.currentPageFailed
                    padding: Theme.md
                    text: I18n.t("reader.pageFailed", I18n.isolate(tab.pageLabel(view.currentPage)))
                    color: Theme.ink
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                    background: TipSurface {}
                }
                // ---- banner: the document has no text layer (scanned pages)
                PageBanner {
                    id: noTextBanner
                    property bool dismissed: preferences.textNoticeClosed(tab.sourcePath)
                    anchors { top: parent.top; left: parent.left; right: vbar.left }
                    visible: view.textReady && !view.hasText && !dismissed && !AppState.chromeHidden
                    iconName: "info"
                    text: I18n.t("find.noText")
                    onClosed: { dismissed = true; preferences.closeTextNotice(tab.sourcePath) }
                }

                FindBar {
                    id: findBar
                    results: bookSearch
                    homeX: vbar.x < parent.width / 2 ? vbar.x + vbar.width + Theme.sm : vbar.x - Theme.sm - width
                    homeY: noTextBanner.y + noTextBanner.height + Theme.sm
                    onAdvancedRequested: tab.openSearch()
                }

                TipSurface { // the middle click that AutoScroll steers from
                    visible: view.autoScrollSteered
                    x: view.autoScrollOrigin.x - width / 2
                    y: view.autoScrollOrigin.y - height / 2
                    width: Theme.iconButton
                    height: width
                    radius: width / 2
                    IconImage {
                        anchors.centerIn: parent
                        source: Theme.icon("my_location")
                        sourceSize.width: Theme.iconSize; sourceSize.height: Theme.iconSize
                        color: Theme.ink
                    }
                }
                // AutoScroll indicator
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: Theme.sm
                    visible: view.autoScrolling
                    width: autoLabel.implicitWidth + Theme.lg
                    height: 26
                    radius: Theme.radiusControl
                    color: Theme.inkStrong
                    opacity: 0.85
                    Label {
                        id: autoLabel
                        anchors.centerIn: parent
                        text: view.autoScrollSteered ? I18n.t("autoScroll.steered")
                            : view.autoScrollPaused ? I18n.t("autoScroll.paused") : I18n.t("autoScroll.active", view.autoScrollStep)
                        color: Theme.raised
                        font.pixelSize: Theme.fontCaption
                    }
                }

                // ---- the file was changed by another program, or is not there any more
                PageBanner {
                    anchors { top: parent.top; left: parent.left; right: parent.right }
                    visible: tab.fileGone || tab.changedOutside && !tab.keepOld
                    text: I18n.t(tab.fileGone ? "reader.gone" : "reader.changedOutside")
                    onVisibleChanged: if (visible) Accessible.announce(text, Accessible.Polite)
                    closable: !tab.fileGone
                    onClosed: tab.keepOld = true
                    AtlasButton { visible: tab.fileGone; text: I18n.t("reader.locate"); onClicked: locateDialog.open() }
                    AtlasButton { visible: !tab.fileGone; text: I18n.t("action.reload"); enabled: !bookmarkModel.saving; onClicked: tab.reload() }
                }

                // ---- read mode / full screen mini bar
                // Moving the mouse brings the bar up; so does Tab, and then the bar has the keyboard.
                HoverHandler {
                    enabled: AppState.chromeHidden && view.tool <= ReaderViewport.SelectTool
                    onPointChanged: miniTimer.restart()
                }
                TipSurface {
                    id: miniBar
                    readonly property bool used: {
                        for (let item = Window.activeFocusItem; item; item = item.parent)
                            if (item === miniRow) return true
                        return false
                    }
                    readonly property bool shown: miniHover.hovered || miniTimer.running || used
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Theme.lg
                    visible: AppState.chromeHidden && opacity > 0 // hidden, it takes no clicks
                    opacity: shown ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.normal } }
                    width: miniRow.implicitWidth + Theme.lg
                    height: Theme.commandBarHeight
                    radius: Theme.radiusSurface
                    HoverHandler { id: miniHover }
                    Timer { id: miniTimer; interval: 2200 }
                    Connections {
                        target: view
                        function onCurrentPageChanged() { if (AppState.chromeHidden) miniTimer.restart() }
                    }
                    Connections {
                        target: AppState
                        function onChromeHiddenChanged() {
                            if (!AppState.chromeHidden) return
                            miniTimer.restart()
                            if (AppState.fullScreen && tab.visible && readerController.rowCount() > 1) tab.toastRequested(I18n.t("view.hiddenTabs"))
                        }
                    }
                    RowLayout {
                        id: miniRow
                        anchors.centerIn: parent
                        spacing: 2
                        AtlasIconButton { id: miniFirst; iconName: "chevron_left"; mirrorIcon: true; text: I18n.t("nav.previousPage"); onClicked: view.previousPage() }
                        PageBox {
                            id: miniPage
                            view: view
                            labels: tab.hasLabels
                            Layout.leftMargin: Theme.xs
                            Layout.rightMargin: Theme.xs
                            implicitHeight: 24 + Theme.scriptExtra
                            onRefused: (typed) => tab.noSuchPage(typed)
                        }
                        AtlasIconButton { iconName: "chevron_right"; mirrorIcon: true; text: I18n.t("nav.nextPage"); onClicked: view.nextPage() }
                        AtlasIconButton { iconName: "zoom_out"; text: I18n.t("zoom.out"); onClicked: view.zoomStep(-1) }
                        AtlasIconButton { iconName: "zoom_in"; text: I18n.t("zoom.in"); onClicked: view.zoomStep(1) }
                        AtlasIconButton { iconName: "page_fit"; text: I18n.t("zoom.fitPage"); shortcutHint: "Ctrl+0"; choice: true; on: view.fitMode === ReaderViewport.Page; onClicked: view.fitMode = ReaderViewport.Page }
                        AtlasIconButton { iconName: "arrow_autofit_width"; text: I18n.t("zoom.fitWidth"); shortcutHint: "Ctrl+2"; choice: true; on: view.fitMode === ReaderViewport.Width; onClicked: view.fitMode = ReaderViewport.Width }
                        AtlasIconButton { iconName: "search"; text: I18n.t("find.title"); shortcutHint: "Ctrl+F"; onClicked: tab.openFind() }
                        AtlasButton {
                            kind: "quiet"
                            iconName: "full_screen_minimize"
                            text: AppState.fullScreen ? I18n.t("view.exitFullScreen") : I18n.t("view.exitReadMode")
                            Accessible.description: "Esc"
                            onClicked: { AppState.readMode = false; AppState.fullScreen = false }
                        }
                    }
                }
            }

            PanelSplitter {
                visible: !AppState.chromeHidden
                Layout.fillHeight: true
                trailing: true
                open: preferences.rightPanel !== ""
                name: I18n.t("panel.right")
                narrowest: 260
                widest: 560
                panelWidth: preferences.rightPanelWidth
                onMoved: (width) => preferences.rightPanelWidth = width
                onToggled: tab.toggleRightPanel()
            }
            Later {
                id: searchPanelLater
                Layout.preferredWidth: preferences.rightPanelWidth
                Layout.fillHeight: true
                visible: preferences.rightPanel === "search" && !AppState.chromeHidden
                wanted: visible
                SearchPanel {
                    results: bookSearch
                    canMark: hub.annotations.canEdit
                    documentTitle: tab.documentTitle
                    sourcePath: tab.sourcePath
                    onToastRequested: (text) => tab.toastRequested(text)
                    onProblemReported: (text) => tab.problemReported(text)
                    onMarkRequested: (leftOut) => hub.markHits(leftOut)
                    onCloseRequested: tab.closeSearch()
                }
            }
            Later {
                id: formatPanelLater
                Layout.preferredWidth: Math.max(preferences.rightPanelWidth, Theme.touch ? 312 : 260)
                Layout.fillHeight: true
                visible: preferences.rightPanel === "format" && !AppState.chromeHidden
                wanted: visible
                FormatPanel {
                    view: tab.viewport
                    annotations: hub.annotations
                    onCloseRequested: tab.closeSearch()
                    onSavedStyleChosen: (index) => hub.useSavedStyle(index)
                }
            }
        }

        // ---- status bar (Foxit layout: navigation leading, zoom trailing)
        FocusScope {
            id: statusArea
            // The ribbon has the rest: with large buttons they ran off a small window.
            readonly property bool roomy: tab.width >= (Theme.touch ? 1000 : 700)
            Layout.fillWidth: true
            readonly property bool autoHide: preferences.statusBarMode === 1
            property bool asked: false
            onActiveFocusChanged: if (!activeFocus) asked = false
            readonly property bool shown: !AppState.chromeHidden && (asked || preferences.statusBarMode !== 2
                && (!autoHide || statusHover.hovered || activeFocus))
            Layout.preferredHeight: AppState.chromeHidden || preferences.statusBarMode === 2 && !asked ? 0
                : autoHide ? (shown ? Theme.statusBarHeight : 6) : Theme.statusBarHeight
            visible: Layout.preferredHeight > 0
            HoverHandler { id: statusHover }
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: statusMenuLater.get().popup() }
            Later {
                id: statusMenuLater
                StatusBarMenu { id: statusMenu }
            }

        Rectangle {
            anchors.fill: parent
            visible: statusArea.shown
            color: Theme.chrome
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.chromeLine }

            RowLayout {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 0

                component StatusButton: AtlasToolButton {
                    implicitHeight: Math.min(Theme.toolButton, Theme.statusBarHeight - 2)
                    mirrorIcon: true
                }

                StatusButton { iconName: "arrow_previous"; text: I18n.t("nav.firstPage"); shortcutHint: "Ctrl+Home"; enabled: view.hasPreviousPage; onClicked: view.firstPage() }
                StatusButton { iconName: "chevron_left"; text: I18n.t("nav.previousPage"); shortcutHint: "Ctrl+Page Up"; enabled: view.hasPreviousPage; onClicked: view.previousPage() }
                PageBox {
                    id: pageBox
                    view: view
                    labels: tab.hasLabels
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    implicitHeight: Math.min(24 + Theme.scriptExtra, statusArea.height - 6)
                    onRefused: (typed) => tab.noSuchPage(typed)
                    onDone: statusArea.asked = false
                }
                StatusButton { iconName: "chevron_right"; text: I18n.t("nav.nextPage"); shortcutHint: "Ctrl+Page Down"; enabled: view.hasNextPage; onClicked: view.nextPage() }
                StatusButton { iconName: "arrow_next"; text: I18n.t("nav.lastPage"); shortcutHint: "Ctrl+End"; enabled: view.hasNextPage; onClicked: view.lastPage() }
                Rectangle { width: 1; Layout.preferredHeight: 16; color: Theme.chromeLine; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                StatusButton {
                    iconName: "eye_off"
                    visible: !hub.annotations.showAll && hub.annotations.count > 0
                    text: I18n.t("comments.showAll")
                    help: I18n.t("comments.hidden")
                    shortcutHint: "Ctrl+8"
                    onClicked: hub.annotations.showAll = true
                }
                StatusButton { iconName: "arrow_left"; visible: statusArea.roomy; text: I18n.t("nav.previousView"); shortcutHint: "Alt+Left"; enabled: view.canGoBack; onClicked: view.goBack() }
                StatusButton { iconName: "arrow_right"; visible: statusArea.roomy; text: I18n.t("nav.nextView"); shortcutHint: "Alt+Right"; enabled: view.canGoForward; onClicked: view.goForward() }

                Item { Layout.fillWidth: true }

                // N5.1: shown only when Atlas may not change this PDF; explains why on click.
                AbstractButton {
                    id: capabilityChip
                    readonly property string state: tab.capability && tab.capability.checked ? tab.capability.state : ""
                    visible: preferences.showDocumentStatus && state.length > 0 && state !== "writable"
                    Layout.rightMargin: Theme.sm
                    implicitHeight: 24
                    implicitWidth: chipRow.implicitWidth + 14
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    Accessible.role: Accessible.Button
                    Accessible.name: I18n.t("capability.title") + ": " + chipLabel.text
                    onClicked: capabilityPopup.open()
                    background: Rectangle {
                        radius: Theme.radiusControl
                        color: capabilityChip.hovered ? Theme.hover : Theme.warningSoft
                        border.width: capabilityChip.visualFocus ? 2 : 1
                        border.color: capabilityChip.visualFocus ? Theme.focusRing : Theme.line
                    }
                    contentItem: Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 4
                        IconImage {
                            anchors.verticalCenter: parent.verticalCenter
                            source: Theme.icon(({ unknown: "info", damaged: "warning", changed: "warning", signed: "signature" })[capabilityChip.state] || "lock_closed")
                            sourceSize.width: 12
                            sourceSize.height: 12
                            color: Theme.ink
                        }
                        Text {
                            id: chipLabel
                            anchors.verticalCenter: parent.verticalCenter
                            text: capabilityChip.state.length > 0 ? I18n.t("capability.state." + capabilityChip.state) : ""
                            color: Theme.ink
                            font.family: I18n.uiFamily
                            font.pixelSize: Theme.fontCaption
                        }
                    }
                    Popup {
                        id: capabilityPopup
                        y: -implicitHeight - 6
                        x: capabilityChip.mirrored ? 0 : capabilityChip.width - width
                        width: 340
                        padding: Theme.md
                        focus: true
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                        background: TipSurface { radius: Theme.radiusSurface }
                        contentItem: ColumnLayout {
                            focus: true
                            spacing: Theme.sm
                            Accessible.role: Accessible.Dialog
                            Accessible.name: I18n.t("capability.title")
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: I18n.t("capability.title")
                                color: Theme.ink
                                font.family: I18n.uiFamily
                                font.weight: Font.DemiBold
                            }
                            Repeater {
                                model: tab.capability && tab.capability.reasons ? tab.capability.reasons : []
                                delegate: Label {
                                    required property string modelData
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: "• " + I18n.t("capability.reason." + modelData)
                                    color: Theme.ink
                                    wrapMode: Text.WordWrap
                                    font.pixelSize: Theme.fontCaption
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                visible: !!tab.capability && tab.capability.canKeepLocalResearch === true
                                text: I18n.t("capability.local")
                                color: Theme.muted
                                wrapMode: Text.WordWrap
                                font.pixelSize: Theme.fontCaption
                            }
                            AtlasButton {
                                Layout.alignment: Qt.AlignRight
                                iconName: "arrow_sync"
                                text: I18n.t("capability.recheck")
                                onClicked: { readerController.recheckCapabilities(tab.index); capabilityPopup.close() }
                            }
                        }
                    }
                }

                StatusButton {
                    iconName: "arrow_bidirectional_left_right"
                    visible: preferences.scrollLock
                    text: I18n.t("view.lockSideways")
                    choice: true
                    on: AppState.lockSideways
                    onClicked: AppState.lockSideways = !AppState.lockSideways
                }
                StatusButton {
                    iconName: "arrow_bidirectional_up_down"
                    visible: preferences.scrollLock
                    text: I18n.t("view.lockUpDown")
                    choice: true
                    on: AppState.lockUpDown
                    onClicked: AppState.lockUpDown = !AppState.lockUpDown
                }
                Rectangle { visible: preferences.scrollLock; width: 1; Layout.preferredHeight: 16; color: Theme.chromeLine; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                Repeater { // page display (Foxit status bar)
                    model: [
                        { icon: "document_one_page", key: "cmd.singlePage", mode: 0 },
                        { icon: "document_page_break", key: "cmd.continuous", mode: 1 },
                        { icon: "book", key: "cmd.facing", mode: 2 },
                        { icon: "document_landscape_split", key: "cmd.continuousFacing", mode: 3 }
                    ]
                    delegate: StatusButton {
                        visible: statusArea.roomy
                        required property var modelData
                        mirrorIcon: false
                        iconName: modelData.icon
                        text: I18n.t(modelData.key)
                        choice: true
                        on: view.pageDisplay === modelData.mode
                        onClicked: view.pageDisplay = modelData.mode
                    }
                }
                Rectangle { width: 1; Layout.preferredHeight: 16; color: Theme.chromeLine; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                StatusButton { iconName: "zoom_out"; mirrorIcon: false; text: I18n.t("zoom.out"); shortcutHint: "Ctrl+-"; onClicked: view.zoomStep(-1) }
                Slider {
                    id: zoomSlider
                    visible: statusArea.roomy
                    Layout.preferredWidth: tab.width > 900 ? 120 : 80
                    from: Math.log(0.05)   // the whole range Atlas can zoom
                    to: Math.log(64)
                    value: Math.log(view.zoom)
                    onMoved: view.zoom = Math.exp(value)
                    Accessible.name: I18n.t("zoom.level")
                    Accessible.description: Math.round(view.zoom * 100) + "%" // its own value is not one to read out
                    background: Rectangle {
                        x: zoomSlider.leftPadding
                        y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                        width: zoomSlider.availableWidth
                        height: 2
                        color: Theme.controlBorder
                    }
                    handle: Rectangle {
                        x: zoomSlider.leftPadding + zoomSlider.visualPosition * (zoomSlider.availableWidth - width)
                        y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                        implicitWidth: 8
                        implicitHeight: 14
                        radius: Theme.radiusSmall
                        color: zoomSlider.pressed ? Theme.accent : Theme.raised
                        border.width: zoomSlider.visualFocus ? 2 : 1
                        border.color: zoomSlider.visualFocus ? Theme.focusRing : Theme.ink
                    }
                }
                StatusButton { iconName: "zoom_in"; mirrorIcon: false; text: I18n.t("zoom.in"); shortcutHint: "Ctrl++"; onClicked: view.zoomStep(1) }
                ZoomBox {
                    id: percentBox
                    view: view
                    implicitHeight: Math.min(24 + Theme.scriptExtra, statusArea.height - 6)
                    Layout.leftMargin: 4
                    listOpen: percentMenuLater.item !== null && percentMenuLater.item.visible
                    onListRequested: {
                        const list = percentMenuLater.get()
                        list.draw() // its height is needed before it opens
                        list.popup(percentBox, 0, -list.implicitHeight)
                    }
                    Later {
                        id: percentMenuLater
                        AtlasMenu {
                            id: percentMenu
                            Repeater {
                                model: AppState.zoomLevels
                                delegate: AtlasMenuItem {
                                    required property var modelData
                                    text: I18n.isolate((Math.round(modelData * 10000) / 100) + "%")
                                    choice: true
                                    on: view.fitMode === ReaderViewport.None && Math.abs(view.zoom - modelData) < 0.0005
                                    onTriggered: view.zoom = modelData
                                }
                            }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { text: I18n.t("zoom.actualSize") + "\tCtrl+1"; onTriggered: view.actualSize() }
                            AtlasMenuItem { text: I18n.t("zoom.fitPage") + "\tCtrl+0"; choice: true; on: view.fitMode === ReaderViewport.Page; onTriggered: view.fitMode = ReaderViewport.Page }
                            AtlasMenuItem { text: I18n.t("zoom.fitWidth") + "\tCtrl+2"; choice: true; on: view.fitMode === ReaderViewport.Width; onTriggered: view.fitMode = ReaderViewport.Width }
                            AtlasMenuItem { text: I18n.t("zoom.fitHeight"); choice: true; on: view.fitMode === ReaderViewport.Height; onTriggered: view.fitMode = ReaderViewport.Height }
                            AtlasMenuItem { text: I18n.t("zoom.fitVisible") + "\tCtrl+3"; onTriggered: view.fitVisible() }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { text: I18n.t("zoom.zoomTo") + "\tCtrl+M"; onTriggered: tab.commandRequested("zoomTo") }
                        }
                    }
                }
                Rectangle { width: 1; Layout.preferredHeight: 16; color: Theme.chromeLine; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                StatusButton { iconName: "full_screen_maximize"; mirrorIcon: false; text: I18n.t("cmd.fullScreen"); shortcutHint: "F11"; onClicked: AppState.fullScreen = true }
            }
        }
        }
    }

    // ---- status view: loading, password and errors
    ColumnLayout {
        visible: !tab.ready
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 56)
        spacing: Theme.md

        AtlasSpinner {
            Layout.alignment: Qt.AlignHCenter
            busy: tab.status === "loading"
        }
        Timer {
            interval: 2000
            running: tab.visible && tab.status === "loading"
            onTriggered: { tab.slow = true; readerController.askFileSize(tab.sourcePath) }
        }
        IconImage {
            Layout.alignment: Qt.AlignHCenter
            visible: tab.status !== "loading"
            source: Theme.icon(tab.status === "passwordRequired" ? "lock_closed" : "warning")
            sourceSize.width: 40
            sourceSize.height: 40
            color: tab.status === "passwordRequired" ? Theme.accent : Theme.warning
        }
        Label {
            Layout.fillWidth: true
            text: I18n.contentIn(tab.title, I18n.systemFamily)
            color: Theme.ink
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
        }
        Label {
            Layout.fillWidth: true
            text: tab.status === "loading" ? !tab.slow || tab.fileSize < 1e8 ? I18n.t("reader.state.loading")
                    : I18n.t("reader.state.loadingSize", I18n.ltr(I18n.locale.formattedDataSize(tab.fileSize, 0)))
                : tab.status === "passwordRequired"
                    ? (tab.detail === "incorrect-password" ? I18n.t("reader.state.wrongPassword") : I18n.t("reader.state.password"))
                : tab.status === "missing" ? I18n.t("reader.state.missing")
                : tab.status === "noAccess" ? I18n.t("reader.state.noAccess")
                : tab.status === "unsupportedSecurity" ? I18n.t("reader.state.unsupportedSecurity")
                : tab.status === "failed" && tab.detail !== "too-large" && tab.detail !== "no-memory" ? I18n.t("reader.state.failed")
                : I18n.t(tab.detail === "too-large" ? "reader.state.tooLarge" : tab.detail === "no-memory" ? "reader.state.noMemory" : tab.detail === "empty-file" ? "reader.state.empty" : tab.detail === "not-pdf" ? "reader.state.notPdf" : "reader.state.malformed")
            color: tab.detail === "incorrect-password" ? Theme.danger : Theme.muted
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
        AtlasTextField {
            id: passwordField
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(360, parent.width)
            visible: tab.status === "passwordRequired"
            placeholderText: I18n.t("reader.passwordPlaceholder")
            wrong: tab.detail === "incorrect-password" && text.length === 0
            echoMode: shown ? TextInput.Normal : TextInput.Password
            property bool shown: false
            property bool capsLock: false
            leftPadding: Theme.md + (I18n.rtl ? eye.width : 0)
            rightPadding: Theme.md + (I18n.rtl ? 0 : eye.width)
            Keys.onPressed: event => { event.accepted = false; capsLock = atlasSystem.capsLock() }
            Keys.onReleased: event => { event.accepted = false; capsLock = atlasSystem.capsLock() }
            onActiveFocusChanged: if (activeFocus) capsLock = atlasSystem.capsLock()
            AtlasIconButton {
                id: eye
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 2 }
                width: height
                iconSize: 18
                iconName: passwordField.shown ? "eye_off" : "eye"
                text: I18n.t(passwordField.shown ? "reader.hidePassword" : "reader.showPassword")
                onClicked: { passwordField.shown = !passwordField.shown; passwordField.forceActiveFocus() }
            }
            selectByMouse: true
            Accessible.name: I18n.t("reader.passwordPlaceholder")
            Accessible.description: I18n.t("reader.passwordNotSaved")
            onVisibleChanged: {
                if (visible) { forceActiveFocus(); return }
                text = ""
                shown = false
                // Once the book opens the field hides: hand the keyboard to the pages.
                focus = false
                view.forceActiveFocus()
            }
            onAccepted: {
                if (text.length === 0) return
                const submitted = text
                text = ""
                readerController.submitPassword(tab.index, submitted)
            }
        }
        Label {
            Layout.fillWidth: true
            visible: passwordField.visible && passwordField.capsLock && passwordField.activeFocus
            text: I18n.t("reader.capsLock")
            color: Theme.ink
            horizontalAlignment: Text.AlignHCenter
            onVisibleChanged: if (visible) Accessible.announce(text, Accessible.Polite)
        }
        AtlasButton {
            Layout.alignment: Qt.AlignHCenter
            visible: tab.status === "passwordRequired"
            enabled: passwordField.text.length > 0
            kind: "primary"
            iconName: "lock_closed"
            text: I18n.t("reader.unlock")
            Accessible.description: I18n.t("reader.passwordNotSaved")
            onClicked: {
                const submitted = passwordField.text
                passwordField.text = ""
                readerController.submitPassword(tab.index, submitted)
            }
        }
        Label {
            Layout.fillWidth: true
            visible: tab.status === "passwordRequired"
            text: I18n.t("reader.passwordNotSaved")
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
            horizontalAlignment: Text.AlignHCenter
        }
        Label {
            Layout.fillWidth: true
            text: I18n.path(tab.sourcePath)
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
            elide: Text.ElideMiddle
            horizontalAlignment: Text.AlignHCenter
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            visible: tab.status !== "loading" || tab.slow // a slow opening can be stopped
            AtlasButton {
                visible: tab.status !== "passwordRequired" && tab.status !== "loading"
                kind: "primary"
                text: I18n.t("action.tryAgain")
                onClicked: readerController.retryAt(tab.index)
            }
            AtlasButton { // it was moved or renamed
                visible: tab.status === "missing"
                text: I18n.t("reader.locate")
                onClicked: locateDialog.open()
            }
            AtlasButton {
                text: I18n.t(tab.status === "loading" ? "prefs.cancel" : "tab.closeThis")
                onClicked: readerController.closeAt(tab.index)
            }
        }
    }

    // ---- page context menu (Foxit: right-click on the page)
    Later {
        id: pageMenuLater
        AtlasMenu {
            id: pageMenu
            property var link: ({})
            readonly property string address: link.kind === "uri" ? link.target : ""
            property point at
            property bool canPaste: false
            property bool canPasteComment: false
            onAboutToShow: { canPaste = hub.canPaste(); canPasteComment = hub.annotations.canPaste() }
            readonly property bool marked: view.selectedText.length > 0
            AtlasMenuItem {
                applies: pageMenu.link.fx !== undefined || pageMenu.link.kind === "file" || pageMenu.link.kind === "named"
                iconName: pageMenu.link.kind === "file" ? "open" : "document_one_page"
                text: tab.linkName(pageMenu.link)
                onTriggered: view.followLinkAt(pageMenu.at.x, pageMenu.at.y)
            }
            AtlasMenuItem {
                applies: pageMenu.address.length > 0
                iconName: "open"
                text: I18n.t(/^mailto:/i.test(pageMenu.address) ? "link.emailOpen" : "link.open")
                onTriggered: view.followLinkAt(pageMenu.at.x, pageMenu.at.y)
            }
            AtlasMenuItem {
                applies: pageMenu.address.length > 0
                text: I18n.t("link.copy")
                onTriggered: readerController.copyText(pageMenu.address)
            }
            AtlasMenuSeparator {}
            AtlasMenuItem { applies: view.hasSelection; iconName: "copy"; text: I18n.t("action.copy") + "\tCtrl+C"; onTriggered: view.copySelection() }
            AtlasMenuItem { applies: view.hasSelection; text: I18n.t("action.copyJoined"); onTriggered: view.copySelection(true) }
            AtlasMenuItem {
                applies: pageMenu.canPaste
                iconName: "clipboard"
                text: I18n.t("action.paste") + "\tCtrl+V"
                onTriggered: hub.paste(pageMenu.at.x, pageMenu.at.y)
            }
            AtlasMenuItem {
                applies: pageMenu.canPaste && pageMenu.canPasteComment
                text: I18n.t("comment.pasteInPlace") + "\tCtrl+Shift+V"
                onTriggered: hub.annotations.pasteInPlace(view.pageNumberAt(pageMenu.at.x, pageMenu.at.y) - 1)
            }
            AtlasMenuItem { applies: pageMenu.marked; iconName: "search"; text: I18n.t("find.title") + "\tCtrl+F"; onTriggered: tab.openFind() }
            AtlasMenuItem { applies: pageMenu.marked; iconName: "text_word_count"; text: I18n.t("wordCount.title"); onTriggered: tab.commandRequested("wordCount") }
            AtlasMenuItem { applies: view.hasText; text: I18n.t("action.selectAll") + "\tCtrl+A"; onTriggered: view.selectAll() }
            AtlasMenuItem { applies: view.hasText && !pageMenu.marked; text: I18n.t("action.selectAllPage"); onTriggered: view.selectAllOnPage() }
            AtlasMenuItem {
                applies: !pageMenu.marked && hub.comments.total > 0
                text: I18n.t("comments.selectPage")
                onTriggered: { hub.annotations.selectPage(view.pageNumberAt(pageMenu.at.x, pageMenu.at.y) - 1); view.forceActiveFocus() }
            }
            AtlasMenuSeparator {}
            Repeater {
                model: CommentTools.all.filter(t => CommentTools.marksText(t.tool))
                delegate: AtlasMenuItem {
                    required property var modelData
                    applies: pageMenu.marked && hub.annotations.canEdit
                    iconName: modelData.icon
                    text: I18n.t(modelData.key) + (modelData.keys.length > 0 ? "\t" + modelData.keys : "")
                    onTriggered: hub.mark(modelData.tool)
                }
            }
            AtlasMenuItem { applies: hub.annotations.canEdit && !pageMenu.marked; iconName: "note"; text: I18n.t("comment.addNoteHere"); onTriggered: hub.addNote(pageMenu.at.x, pageMenu.at.y) }
            AtlasMenuItem { iconName: "bookmark_add"; text: I18n.t("bookmarks.add") + "\tCtrl+B"; onTriggered: tab.addBookmarkHere() }
            AtlasMenuSeparator {}
            AtlasMenuItem { applies: !pageMenu.marked && view.canGoBack; iconName: "arrow_left"; text: I18n.t("nav.previousView") + "\tAlt+Left"; onTriggered: view.goBack() }
            AtlasMenuItem { applies: !pageMenu.marked && view.canGoForward; iconName: "arrow_right"; text: I18n.t("nav.nextView") + "\tAlt+Right"; onTriggered: view.goForward() }
            AtlasMenuSeparator {}
            AtlasMenuItem { applies: !pageMenu.marked; iconName: "zoom_in"; text: I18n.t("zoom.in") + "\tCtrl++"; onTriggered: view.zoomStep(1) }
            AtlasMenuItem { applies: !pageMenu.marked; iconName: "zoom_out"; text: I18n.t("zoom.out") + "\tCtrl+-"; onTriggered: view.zoomStep(-1) }
            AtlasMenuItem { applies: !pageMenu.marked; text: I18n.t("zoom.actualSize") + "\tCtrl+1"; onTriggered: view.actualSize() }
            AtlasMenuItem { applies: !pageMenu.marked; text: I18n.t("zoom.fitPage") + "\tCtrl+0"; choice: true; on: view.fitMode === ReaderViewport.Page; onTriggered: view.fitMode = ReaderViewport.Page }
            AtlasMenuItem { applies: !pageMenu.marked; text: I18n.t("zoom.fitWidth") + "\tCtrl+2"; choice: true; on: view.fitMode === ReaderViewport.Width; onTriggered: view.fitMode = ReaderViewport.Width }
            AtlasMenuSeparator {}
            AtlasMenuItem { applies: !pageMenu.marked; iconName: "arrow_rotate_clockwise"; text: I18n.t("cmd.rotateClockwise") + "\tCtrl+Shift++"; onTriggered: view.rotateView(1) }
            AtlasMenuItem { applies: !pageMenu.marked; text: I18n.t("cmd.reverseView"); choice: true; on: view.rightToLeft; onTriggered: view.rightToLeft = !view.rightToLeft }
            AtlasMenuSeparator {}
            AtlasMenuItem { applies: !pageMenu.marked; iconName: "book_open"; text: I18n.t("cmd.readMode") + "\tCtrl+H"; choice: true; on: AppState.readMode; onTriggered: AppState.readMode = !AppState.readMode }
            AtlasMenuItem { applies: !pageMenu.marked; iconName: "full_screen_maximize"; text: I18n.t("cmd.fullScreen") + "\tF11"; choice: true; on: AppState.fullScreen; onTriggered: AppState.fullScreen = !AppState.fullScreen }
            PanelsMenu { applies: !pageMenu.marked && !AppState.chromeHidden; iconName: "panel_left" }
        }
    }
}
