import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import Atlas.Reader

// One book's comments: the annotations, the panel's list and the shared Undo, tied to
// the page view, the overlay and the panels. The screens ask here; this file decides.
Item {
    id: hub

    required property var view              // ReaderViewport
    required property var bookmarks         // BookmarkModel
    required property string sourcePath
    property string documentTitle: ""
    property var pageLabels: []             // empty when the book has none of its own
    property bool copyAllowed: true
    property var overlay: null              // AnnotationOverlay
    property var panel: null                // CommentsPanel
    readonly property alias annotations: annotations
    readonly property alias comments: comments
    readonly property alias history: history
    signal toastRequested(string text)
    signal problemReported(string text)
    signal searchRequested()
    signal panelRequested(string name)   // shown even from Read mode or a narrow window
    signal formatRequested()

    AnnotationDocument {
        id: annotations
        service: annotationService
        author: preferences.identityName.trim() || preferences.systemUserName
        onRefused: (reason) => hub.warn(CommentTools.refusal(reason))
        onStatusChanged: if (hub.waiting.length > 0) hub.importFiles([])
        onImported: (error, added, already, leftOut, simplified, reviewed, unread) => {
            if (error.length > 0 && unread.length < 2) return hub.warn(I18n.t("comments.importError." + error))
            if (unread.length > 0) hub.warn(I18n.t("comments.importedNot", unread.map(name => I18n.isolate(name)).join("\n")))
            if (error.length > 0) return
            const statuses = reviewed > 0 ? "\n" + I18n.t("comments.importedStatus", reviewed) : ""
            if (added === 0) return hub.say(I18n.t("comments.importedBefore") + statuses)
            const words = leftOut > 0 ? I18n.t("comments.importedSome", added, leftOut) : I18n.t("comments.imported", added)
            hub.say((simplified > 0 ? words + "\n" + I18n.t("comments.importedPlain") : words) + statuses)
        }
        onAboutToSave: { hub.overlay.finishWriting(); if (hub.panel) hub.panel.finishWriting() }
        onStepped: (page) => { if (hub.view.pageFrame(page).y >= hub.view.height || hub.view.pageFrame(page).height <= 0
                                   || hub.view.pageFrame(page).y + hub.view.pageFrame(page).height <= 0) hub.view.goToPage(page + 1) }
        onPdfFollowed: (added, updated, removed, conflicts, left) => {
            if (left > 0) hub.warn(I18n.t("comments.left", left))
            else if (conflicts > 0) hub.warn(I18n.t("comments.conflicts", conflicts))
            else if (added + updated + removed > 0) hub.say(I18n.t("comments.followed"))
        }
    }
    CommentsModel {
        id: comments
        document: annotations
        onMarkedTextNeeded: (ids) => hub.view.requestMarkedText(ids)
        onExportFinished: (error, target, leftOut) => {
            const file = decodeURIComponent(String(target).split(/[\\/]/).pop())
            const opens = hub.opensAfter
            hub.opensAfter = false
            if (opens && error.length === 0) {
                if (/\.pdf$/i.test(file)) return readerController.openLocalFile(target)
                if (/\.csv$/i.test(file)) Qt.openUrlExternally(target)
            }
            if (error.length === 0) hub.say(leftOut > 0 ? I18n.t("comments.exportedSome", file, leftOut) : I18n.t("comments.exported", file))
            else hub.warn(I18n.t("comments.exportError." + error))
        }
    }
    DocumentHistory { id: history; bookmarks: hub.bookmarks; annotations: annotations }

    function say(text) { if (text.length > 0) toastRequested(text) }
    function warn(text) { if (text.length > 0) problemReported(text) }
    // Not until the reader has said which book and which file this is: comments read from
    // a file that is then put back would pass for saved ones.
    readonly property string held: ["differentBook", "recoveryRequired", "recoveredReopen"].indexOf(bookmarks.statusReason) >= 0 ? bookmarks.statusReason : ""
    function attach() {
        if (held.length > 0) annotations.detach()
        else if (bookmarks.documentId.length > 0) annotations.attach(sourcePath, bookmarks.documentId)
    }
    Component.onCompleted: attach()
    Connections { target: hub.bookmarks; function onStatusChanged() { hub.attach() } }

    Connections { target: hub.annotations; function onShownForNew() { hub.say(I18n.t("comments.shownForNew")) } }

    // ---- each tool draws with its own style
    function useStyle(name) {
        const style = preferences.toolStyles[name]
        if (!style) return
        view.inkColor = style.color
        view.inkWidth = style.width
        view.inkOpacity = style.opacity
        view.inkStyle = style
    }
    Binding { target: hub.view; property: "keepTool"; value: preferences.keepTool }
    Binding { target: hub.view; property: "tidyShapes"; value: preferences.tidyShapes }
    Binding { target: hub.view; property: "noteSigns"; value: preferences.noteSigns }
    Binding { target: hub.view; property: "inkChooses"; value: preferences.inkChooses }
    Binding { target: hub.view; property: "wordsInNote"; value: preferences.wordsInNote && hub.copyAllowed }
    Binding { target: hub.view; property: "eraserSize"; value: preferences.eraserSize }
    Binding { target: hub.view; property: "eraserPartial"; value: preferences.eraserPartial }
    Binding { target: hub.view; property: "joinStrokesMs"; value: preferences.joinStrokesMs }
    Binding { target: hub.view; property: "penPressure"; value: preferences.penPressure }
    Binding { target: hub.view; property: "pressureResponse"; value: preferences.pressureResponse }
    Binding { target: hub.view; property: "steadyPen"; value: preferences.steadyPen }
    Binding { target: hub.view; property: "penButton"; value: preferences.penButton }
    Connections { target: preferences; function onToolStylesChanged() { hub.useStyle(CommentTools.styleOf(hub.view.tool)) } }
    Connections {
        target: hub.view
        function onToolChanged() { hub.useStyle(CommentTools.styleOf(hub.view.tool)) }
        function onSelectionSettled() {
            const tool = hub.toolWaits
            hub.toolWaits = -1
            if (tool >= 0) hub.useTool(tool)
        }
        function onSearchHitsMarked(count) { hub.say(I18n.t("comments.markedHits", count)) }
        function onMarkedTextReady(texts) { comments.addMarkedText(texts); hub.finishCopy() }
        function onNoteRequested(id, again) { if (again && hub.overlay.isNoteOpen(id)) hub.overlay.closeNote(id); else hub.overlay.openNote(id) }
        function onCommentMade(id) { if (preferences.openNewNotes && !CommentTools.isTyped(annotations.info(id).kind)) hub.overlay.openNote(id) }
        function onAnnotationMenuRequested(id, x, y) { hub.openMenu(id, hub.view, x, y) }
        function onCornersMenuRequested(x, y) { cornersMenuLater.get().popup(hub.view, x, y) }
    }

    // Marks the selected text at once; without one, the tool is chosen. Right after a
    // drag the words may still be on their way.
    property int toolWaits: -1
    function useTool(tool) {
        CommentTools.used(tool)
        overlay.finishWriting() // a click on the ribbon leaves the keyboard where it was
        if (!annotations.canEdit && CommentTools.styleOf(tool).length > 0) { warn(CommentTools.refusal(annotations.status)); return }
        if (CommentTools.marksText(tool) && !CommentTools.marksText(view.tool) && view.selecting()) { toolWaits = tool; return }
        if (CommentTools.marksText(tool) && view.selectedText.length > 0) { mark(tool); return }
        view.tool = view.tool === tool ? ReaderViewport.HandTool : tool
        view.forceActiveFocus()
    }
    readonly property bool canUndo: history.canUndo || view.drawing || view.cornersDropped
    function undo() {
        if (view.undoCorner() || view.bringBackCorners()) return   // of a shape still being drawn, or given up with Esc
        overlay.finishWriting()
        history.undo()
    }
    function redo() { overlay.finishWriting(); history.redo() }
    function mark(tool, color, write) {
        if (color) preferences.setToolStyle(CommentTools.styleOf(tool), { color: color })
        useStyle(CommentTools.styleOf(tool))
        const done = view.markSelection(tool)
        useStyle(CommentTools.styleOf(view.tool))
        view.forceActiveFocus()
        if (done && write) overlay.openNote(annotations.selection[0])
    }
    // Comments when they were copied last, else the words on the clipboard as typewriter text.
    function canPaste() { return annotations.canEdit && (annotations.canPaste() || annotations.pasteText().trim().length > 0) }
    function paste(x, y) {
        const placed = x !== undefined
        if (annotations.canPaste()) return placed ? view.pasteAt(x, y) : annotations.paste(view.currentPage - 1)
        const text = annotations.pasteText().replace(/\r\n?/g, "\n").trim()
        if (text.length === 0) return false
        if (!annotations.canEdit) { warn(CommentTools.refusal(annotations.status)); return false }
        const spot = placed ? view.pasteSpot(x, y) : view.pasteSpot()
        if (spot.page === undefined) return false
        addTyped("typewriter", spot.page, Qt.rect(spot.fx, spot.fy, 0, 0), Qt.point(0, 0), text, preferences.toolStyles.typewriter.fontSize)
        return true
    }
    function addNote(x, y) {
        const spot = view.pasteSpot(x, y)
        if (spot.page === undefined) return
        useStyle("note")
        view.addNote(spot.page, spot.fx, spot.fy)
        useStyle(CommentTools.styleOf(view.tool))
    }
    // tool: "typewriter", "textbox" or "callout", which points at `tip`.
    function addTyped(tool, page, box, tip, text, points) {
        useStyle(tool)
        if (tool === "callout") view.addCallout(page, box, tip, text, points)
        else if (tool === "textbox") view.addTextbox(page, box, text, points)
        else view.addText(page, box.x, box.y, text, points)
        useStyle(CommentTools.styleOf(view.tool))
    }
    function markHits(leftOut) {
        useStyle("highlight")
        view.markSearchHits(leftOut)
        useStyle(CommentTools.styleOf(view.tool))
    }

    // ---- the words under a mark
    property string copying: ""
    function copyMarkedText(id) {
        if (!copyAllowed) { warn(I18n.t("toast.copyNotAllowed")); return }
        copying = id
        if (comments.markedText(id).length > 0) finishCopy()
        else view.requestMarkedText([id])
    }
    function finishCopy() {
        if (copying.length === 0) return
        const text = comments.markedText(copying)
        copying = ""
        if (text.length === 0) { warn(I18n.t("comment.refused.noText")); return }
        readerController.copyText(text)
        say(I18n.t("toast.textCopied"))
    }

    // ---- export (Ctrl+L, Ctrl+I)
    function summarize() {
        if (comments.total === 0) { warn(I18n.t("comments.exportError.nothing")); return }
        summaryLater.get().ask()
    }
    property bool opensAfter: false     // what is being written, once it is there
    Later {
        id: summaryLater
        SummaryDialog {
            id: summary
            annotations: hub.annotations
            comments: hub.comments
            view: hub.view
            transientParent: hub.Window.window
            onAccepted: (type, scope, choices) => {
                const folder = hub.sourcePath.replace(/[\\/][^\\/]*$/, "")
                summaryFile.scope = scope
                summaryFile.choices = choices
                summaryFile.table = type === "csv"
                summaryFile.currentFolder = readerController.fileUrl(folder)
                summaryFile.selectedFile = readerController.fileUrl(folder + "/" + hub.sourcePath.split(/[\\/]/).pop().replace(/\.pdf$/i, "")
                                                                    + " - " + I18n.t("comments.summaryName") + "." + type)
                summaryFile.open()
            }
        }
    }
    FileDialog {
        id: summaryFile
        property string scope: "all"
        property var choices: ({})
        property bool table: false
        title: I18n.t("comments.summarize").replace("…", "")
        fileMode: FileDialog.SaveFile
        nameFilters: [table ? I18n.t("comments.filterCsv") + " (*.csv)" : I18n.t("dialog.pdfFilter") + " (*.pdf)"]
        defaultSuffix: table ? "csv" : "pdf"
        onAccepted: { hub.opensAfter = choices.open; hub.exportTo(selectedFile, scope, choices) }
    }
    function exportComments(scope, highlightsOnly) {
        if (comments.total === 0) { warn(I18n.t("comments.exportError.nothing")); return }
        if (highlightsOnly && !copyAllowed) { warn(I18n.t("toast.copyNotAllowed")); return }
        exportFile.scope = scope
        exportFile.highlights = highlightsOnly
        const folder = sourcePath.replace(/[\\/][^\\/]*$/, "")
        const type = highlightsOnly ? exportFile.textType : exportFile.commentType // the one used last time
        exportFile.selectedNameFilter.index = type
        exportFile.currentFolder = readerController.fileUrl(folder)
        exportFile.selectedFile = readerController.fileUrl(folder + "/" + sourcePath.split(/[\\/]/).pop().replace(/\.pdf$/i, "")
                                  + (highlightsOnly ? [".txt", ".md"] : [".fdf", ".xfdf", ".atlas-comments.json", ".md", ".csv"])[type])
        exportFile.open()
    }
    FileDialog {
        id: exportFile
        property string scope: "all"
        property bool highlights: false
        property int commentType: 0
        property int textType: 0
        title: I18n.t(highlights ? "comments.exportHighlights" : "comments.export").replace("…", "")
        fileMode: FileDialog.SaveFile
        nameFilters: highlights ? [I18n.t("comments.filterText") + " (*.txt)", I18n.t("exchange.filterMarkdown") + " (*.md)"]
                                : [I18n.t("comments.filterFdf") + " (*.fdf)", I18n.t("comments.filterXfdf") + " (*.xfdf)",
                                   I18n.t("comments.filterJson") + " (*.atlas-comments.json *.json)", I18n.t("exchange.filterMarkdown") + " (*.md)",
                                   I18n.t("comments.filterCsv") + " (*.csv)"]
        defaultSuffix: highlights ? "txt" : "fdf" // Windows then changes it with the type chosen
        onAccepted: {
            if (highlights) textType = selectedNameFilter.index
            else commentType = selectedNameFilter.index
            hub.exportTo(selectedFile, scope)
        }
    }
    function importComments() {
        importFile.currentFolder = readerController.fileUrl(sourcePath.replace(/[\\/][^\\/]*$/, ""))
        importFile.open()
    }
    property var waiting: []            // lists of comments that were opened before the book was read
    function importFiles(paths) {
        waiting = waiting.concat(paths)
        if (["none", "loading", "saving"].indexOf(annotations.status) >= 0) return
        const files = waiting
        waiting = []
        if (annotations.canEdit) annotations.importFrom(files.map(path => readerController.fileUrl(path)))
        else warn(I18n.t("comments.importError.pdfUnread"))
    }
    FileDialog {
        id: importFile
        title: I18n.t("comments.import").replace("…", "")
        fileMode: FileDialog.OpenFiles
        nameFilters: [I18n.t("comments.filterImport") + " (*.fdf *.xfdf *.atlas-comments.json *.json *.pdf)"]
        onAccepted: annotations.importFrom(selectedFiles)
    }
    function exportTo(file, scope, choices) {
        const name = String(file).toLowerCase()
        const names = {}
        for (const kind in CommentTools.kinds) names[kind] = I18n.t(CommentTools.kinds[kind].key)
        for (const status of ["accepted", "rejected", "cancelled", "completed", "deferred", "future"]) names["status." + status] = I18n.t("comment.status." + status)
        names["checked"] = I18n.t("comments.checked.yes")
        names["reply"] = I18n.t("comments.reply")
        names["summary"] = I18n.t("comments.summaryTitle", "%1")
        names["count"] = I18n.t("comments.summaryCount", "%1")
        for (const color of comments.allColors) names["color." + color] = CommentTools.colorName(color)
        for (const color in preferences.colorNames) names["named." + color] = preferences.colorNames[color]
        const headings = { page: "comment.page", chapter: "comments.chapter", type: "comments.byType", color: "comments.byColor", author: "comments.byAuthor",
                           date: "comment.modified", status: "comments.byStatus", check: "comments.byCheck", words: "comments.markedText", comment: "comments.text",
                           subject: "comment.subject", created: "comment.created", locked: "comment.locked" }
        for (const column in headings) names["csv." + column] = I18n.t(headings[column])
        comments.exportTo(file, ({ md: "markdown", txt: "text", fdf: "fdf", xfdf: "xfdf", csv: "csv", pdf: "summary" })[name.split(".").pop()] || "json", scope, Object.assign({
            title: documentTitle, pageCount: view.pageCount, pageLabels: pageLabels, names: names,
            pageHeading: I18n.t("comments.page", "%1"), chapters: bookmarks.chapters(), withText: copyAllowed
        }, choices))
    }

    // ---- the menu of one comment (Foxit's order)
    function openMenu(id, from, x, y) {
        const about = annotations.info(id)
        if (about.id === undefined) return
        // On one of several chosen comments the menu is for all of them.
        if ((about.replyTo || "").length === 0 && annotations.selection.indexOf(id) < 0) view.selectAnnotation(id, false)
        const list = menuLater.get()
        list.about = about
        list.fromList = panel !== null && panel.listFocused
        list.at = Qt.point(x, y)
        list.canPaste = from === hub.view && canPaste()
        list.hasTalk = annotations.repliesTo(about.talk).length > 0
        list.popup(from, x, y)
    }
    // Who said what about a comment, each answer under what it answers.
    function talkText(id) {
        return [annotations.info(id)].concat(annotations.repliesTo(id)).map(one => {
            const who = [one.author || I18n.t(CommentTools.kind(one.kind).key), CommentTools.dateText(one.modified || one.created)].filter(s => s).join(", ")
            const indent = "    ".repeat(one.depth === undefined ? 0 : one.depth + 1)
            return indent + who + ": " + one.contents.replace(/\n/g, "\n" + indent)
        }).join("\n")
    }
    // What the look keys and the Format panel change: what is chosen, or else the tool in use.
    readonly property string lookOf: annotations.selectionInfo.count > 0 ? CommentTools.kind(annotations.selectionInfo.kind).style : CommentTools.styleOf(view.tool)
    function useSavedStyle(index) { useLook((preferences.savedStyles[lookOf] || [])[index]) }
    function useColor(index) { useLook({ color: CommentTools.colors[index].value }) }
    function nextColor() {
        const info = annotations.selectionInfo
        const now = info.count > 0 ? info.color : (preferences.toolStyles[lookOf] || {}).color
        useColor(now === undefined ? 0 : (CommentTools.colors.findIndex(c => Qt.colorEqual(c.value, now)) + 1) % CommentTools.colors.length)
    }
    function editNote() { if (annotations.selection.length === 1) overlay.openNote(annotations.selection[0]) }
    function useLook(look) {
        const info = annotations.selectionInfo
        if (!look) return
        if (!(info.count > 0)) {
            if (lookOf.length > 0) preferences.setToolStyle(lookOf, look)
            return
        }
        const mark = annotations.stepMark()
        annotations.styleSelected(look)
        if (CommentTools.isTyped(info.kind)) view.styleText(look)
        annotations.joinSteps(mark)
    }
    function askProperties() { propertiesLater.get().ask() }
    function setAsDefault(about) {
        const style = CommentTools.kind(about.kind).style
        if (style.length === 0) return
        const info = annotations.selectionInfo
        preferences.setToolStyle(style, info.count === 1 ? info : about)
        say(I18n.t("comment.defaultSet"))
    }
    Later {
        id: propertiesLater
        CommentPropertiesDialog { id: properties; annotations: hub.annotations; view: hub.view; transientParent: hub.Window.window }
    }
    Later {
        id: cornersMenuLater
        AtlasMenu { // a right click while a shape is clicked together, as in Foxit
            id: cornersMenu
            AtlasMenuItem { iconName: "checkmark"; text: I18n.t("comment.completeShape") + "\tEnter"; enabled: hub.view.drawing && hub.view.cornersMakeShape(); onTriggered: hub.view.endCorners(true) }
            AtlasMenuItem { text: I18n.t("comment.removeCorner") + "\tBackspace"; onTriggered: hub.view.undoCorner() }
            AtlasMenuItem { text: I18n.t("prefs.cancel") + "\tEsc"; onTriggered: hub.view.endCorners(false) }
        }
    }
    Later {
        id: menuLater
        AtlasMenu {
            id: menu
            property var about: ({})
            property bool fromList: false       // opened there with the menu key
            property point at                   // of the page, where a paste goes
            property bool canPaste: false
            property bool hasTalk: false
            function giveBack() { if (fromList) hub.panel.focusList(); else hub.view.forceActiveFocus() }
            readonly property var info: annotations.selectionInfo
            readonly property bool reply: (about.replyTo || "").length > 0
            readonly property bool several: !reply && info.units > 1
            readonly property var subject: reply ? about : info
            readonly property bool changeable: reply ? about.editable === true : info.editable === true
            readonly property bool arrangeable: !reply && changeable && info.movable > 0
            readonly property bool isMark: !reply && info.markup === true
            readonly property bool onWords: !reply && info.onWords === true
            AtlasMenuItem {
                applies: !menu.several && menu.changeable && (CommentTools.isTyped(menu.about.kind) || menu.reply)
                iconName: "edit"
                text: I18n.t("comment.editText")
                onTriggered: {
                    if (!menu.reply) { hub.overlay.openNote(menu.about.id); return }
                    hub.panelRequested("comments")
                    hub.panel.edit(menu.about.id)
                }
            }
            AtlasMenuItem {
                iconName: "comment"
                text: I18n.t("comment.openNote") + "\tShift+O"
                applies: !menu.several && !menu.reply && !CommentTools.isTyped(menu.about.kind)
                onTriggered: { hub.view.selectAnnotation(menu.about.id, true); hub.overlay.openNote(menu.about.id) }
            }
            AtlasMenuItem {
                applies: !menu.several && annotations.canEdit
                iconName: "arrow_reply"
                text: I18n.t("comment.reply")
                onTriggered: { hub.panelRequested("comments"); hub.panel.reply(menu.about.id) }
            }
            AtlasMenuSeparator {}
            AtlasMenuItem {
                applies: !menu.reply && menu.changeable
                iconName: "cut"
                text: I18n.t("action.cut") + "\tCtrl+X"
                onTriggered: { annotations.cutSelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: !menu.reply
                iconName: "copy"
                text: I18n.t("action.copy") + "\tCtrl+C"
                onTriggered: { annotations.copySelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: menu.canPaste
                iconName: "clipboard"
                text: I18n.t("action.paste") + "\tCtrl+V"
                onTriggered: { hub.paste(menu.at.x, menu.at.y); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: !menu.several && menu.onWords
                text: I18n.t("comment.copyText")
                onTriggered: hub.copyMarkedText(menu.about.id)
            }
            AtlasMenuItem {
                applies: !menu.several && !menu.onWords && (menu.about.contents || "").length > 0
                text: I18n.t("comment.copyText")
                onTriggered: { readerController.copyText(menu.about.contents); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: !menu.several && menu.hasTalk
                text: I18n.t("comment.copyTalk")
                onTriggered: { readerController.copyText(hub.talkText(menu.about.talk)); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: menu.changeable && !menu.isMark && !menu.reply
                text: I18n.t("comment.duplicate")
                onTriggered: { annotations.duplicateSelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: menu.reply ? menu.changeable : menu.info.removable === true
                iconName: "delete"
                text: I18n.t("action.delete") + "\tDel"
                onTriggered: { if (menu.reply) annotations.remove(menu.about.id); else annotations.removeSelected(); menu.giveBack() }
            }
            AtlasMenuSeparator {}
            AtlasMenu {
                title: I18n.t("comment.changeTo")
                applies: menu.isMark && menu.changeable
                Repeater {
                    model: ["highlight", "underline", "strikeout", "squiggly"]
                    delegate: AtlasMenuItem {
                        required property string modelData
                        iconName: CommentTools.kinds[modelData].icon
                        text: I18n.t(CommentTools.kinds[modelData].key)
                        choice: true
                        on: annotations.selectionInfo.kind === modelData
                        onTriggered: annotations.markSelectedAs(modelData)
                    }
                }
            }
            AtlasMenu {
                title: I18n.t("comment.align")
                applies: menu.arrangeable
                enabled: menu.info.movable > 1 && menu.info.page >= 0
                Repeater {
                    model: CommentTools.aligns
                    delegate: AtlasMenuItem {
                        required property var modelData
                        iconName: modelData.icon
                        text: I18n.t("comment.align." + modelData.how)
                        onTriggered: annotations.alignSelected(modelData.how)
                    }
                }
                AtlasMenuSeparator {}
                AtlasMenuItem { text: I18n.t("comment.distributeAcross"); enabled: menu.info.movable > 2; onTriggered: annotations.distributeSelected(false) }
                AtlasMenuItem { text: I18n.t("comment.distributeDown"); enabled: menu.info.movable > 2; onTriggered: annotations.distributeSelected(true) }
            }
            AtlasMenu {
                title: I18n.t("comment.size")
                applies: menu.arrangeable
                enabled: menu.info.movable > 1
                AtlasMenuItem { text: I18n.t("comment.sameWidth"); onTriggered: annotations.matchSelected("width") }
                AtlasMenuItem { text: I18n.t("comment.sameHeight"); onTriggered: annotations.matchSelected("height") }
                AtlasMenuItem { text: I18n.t("comment.sameSize"); onTriggered: annotations.matchSelected("both") }
            }
            AtlasMenu {
                title: I18n.t("comment.rotate")
                applies: hub.view.selectionTurnable && !menu.reply
                AtlasMenuItem { iconName: "arrow_rotate_clockwise"; text: I18n.t("comment.rotateRight"); onTriggered: hub.view.turnSelection(90) }
                AtlasMenuItem { iconName: "arrow_rotate_counterclockwise"; text: I18n.t("comment.rotateLeft"); onTriggered: hub.view.turnSelection(-90) }
            }
            AtlasMenu {
                title: I18n.t("comment.centerOnPage")
                applies: menu.arrangeable
                Repeater {
                    model: CommentTools.pageCenters
                    delegate: AtlasMenuItem {
                        required property var modelData
                        iconName: modelData.icon
                        text: I18n.t(modelData.key)
                        onTriggered: annotations.alignSelected(modelData.how, true)
                    }
                }
            }
            AtlasMenuItem {
                applies: menu.arrangeable
                enabled: menu.several && menu.info.page >= 0
                iconName: "group"
                text: I18n.t("comment.group")
                onTriggered: { annotations.groupSelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: !menu.reply && menu.info.grouped === true && menu.info.removable === true
                iconName: "group_dismiss"
                text: I18n.t("comment.ungroup")
                onTriggered: { annotations.ungroupSelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: menu.arrangeable && menu.info.kind === "ink"
                enabled: menu.several && menu.info.page >= 0
                iconName: "shape_union"
                text: I18n.t("comment.combine")
                onTriggered: { annotations.combineSelected(); menu.giveBack() }
            }
            AtlasMenuItem {
                applies: !menu.reply && menu.info.lockable === true
                iconName: "lock_closed"
                text: I18n.t("comment.locked")
                choice: true
                on: menu.info.locked === true
                onTriggered: annotations.lockSelected(!on)
            }
            AtlasMenuSeparator {}
            AtlasMenu {
                title: I18n.t("comment.setStatus")
                applies: menu.subject.lockable === true
                Repeater {
                    model: CommentTools.statuses
                    delegate: AtlasMenuItem {
                        required property string modelData
                        readonly property string status: modelData === "none" ? "" : modelData
                        text: I18n.t("comment.status." + modelData)
                        choice: true
                        on: menu.subject?.status === status
                        onTriggered: annotations.setReviewStatus(status, menu.reply ? menu.about.id : "")
                    }
                }
            }
            AtlasMenuItem {
                applies: menu.subject.lockable === true
                text: I18n.t("comment.check")
                choice: true
                on: menu.subject.checked === true
                onTriggered: annotations.setCheckmark(!on, menu.reply ? menu.about.id : "")
            }
            AtlasMenuSeparator {}
            AtlasMenuItem {
                text: I18n.t("comment.resetNote")
                applies: hub.overlay !== null && hub.overlay.isNoteOpen(menu.about.id || "")
                onTriggered: hub.overlay.resetNote(menu.about.id)
            }
            AtlasMenuItem {
                text: I18n.t("comment.closeNote")
                applies: hub.overlay !== null && hub.overlay.isNoteOpen(menu.about.id || "")
                onTriggered: { hub.overlay.closeNote(menu.about.id); menu.giveBack() }
            }
            AtlasMenuItem { text: I18n.t("comments.openNotes"); onTriggered: hub.overlay.openAllNotes(annotations.idsWithText()) }
            AtlasMenuItem {
                text: I18n.t("comments.closeNotes")
                applies: hub.overlay !== null && hub.overlay.openCount > 0
                onTriggered: hub.overlay.closeAllNotes()
            }
            AtlasMenuSeparator {}
            AtlasMenuItem {
                text: I18n.t("comment.setDefault")
                applies: !menu.reply && !menu.several && CommentTools.kind(menu.about.kind).style.length > 0
                onTriggered: hub.setAsDefault(menu.about)
            }
            AtlasMenuItem {
                iconName: "options"
                text: I18n.t("comment.format")
                applies: !menu.reply
                onTriggered: hub.formatRequested()
            }
            AtlasMenuItem {
                text: I18n.t("comment.properties")
                onTriggered: propertiesLater.get().ask(menu.reply ? menu.about.id : "")
            }
        }
    }
}
