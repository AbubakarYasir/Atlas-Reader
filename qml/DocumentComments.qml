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

    AnnotationDocument {
        id: annotations
        service: annotationService
        author: preferences.identityName.trim()
        onRefused: (reason) => hub.warn(CommentTools.refusal(reason))
        onAboutToSave: hub.overlay.finishWriting()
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

    // ---- each tool draws with its own style
    function useStyle(name) {
        const style = preferences.toolStyles[name]
        if (!style) return
        view.inkColor = style.color
        view.inkWidth = style.width
        view.inkOpacity = style.opacity
        view.inkFill = style.fill || "transparent"
        view.inkDash = style.dash || ""
    }
    Binding { target: hub.view; property: "keepTool"; value: preferences.keepTool }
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
        function onMarkedTextReady(texts) { comments.addMarkedText(texts); hub.finishCopy() }
        function onNoteRequested(id) { hub.overlay.openNote(id) }
        function onAnnotationMenuRequested(id, x, y) { hub.openMenu(id, hub.view, x, y) }
    }

    // Marks the selected text at once; without one, the tool is chosen.
    function useTool(tool) {
        overlay.finishWriting() // a click on the ribbon leaves the keyboard where it was
        if (!annotations.canEdit && CommentTools.styleOf(tool).length > 0) { warn(CommentTools.refusal(annotations.status)); return }
        if (CommentTools.marksText(tool) && view.selectedText.length > 0) { mark(tool); return }
        view.tool = view.tool === tool ? ReaderViewport.HandTool : tool
        view.forceActiveFocus()
    }
    function undo() { overlay.finishWriting(); history.undo() }
    function redo() { overlay.finishWriting(); history.redo() }
    function mark(tool) {
        useStyle(CommentTools.styleOf(tool))
        view.markSelection(tool)
        useStyle(CommentTools.styleOf(view.tool))
        view.forceActiveFocus()
    }
    function addTyped(page, box, framed, text, points) {
        useStyle(framed ? "textbox" : "typewriter")
        if (framed) view.addTextbox(page, box, text, points)
        else view.addText(page, box.x, box.y, text, points)
        useStyle(CommentTools.styleOf(view.tool))
    }
    function markHits() {
        useStyle("highlight")
        const count = view.markSearchHits()
        useStyle(CommentTools.styleOf(view.tool))
        if (count > 0) say(I18n.t("comments.markedHits", count))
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
                                  + (highlightsOnly ? [".txt", ".md"] : [".fdf", ".xfdf", ".atlas-comments.json", ".md"])[type])
        exportFile.open()
    }
    FileDialog {
        id: exportFile
        property string scope: "all"
        property bool highlights: false
        property int commentType: 0
        property int textType: 0
        title: highlights ? I18n.t("comments.exportHighlights") : I18n.t("comments.export")
        fileMode: FileDialog.SaveFile
        nameFilters: highlights ? [I18n.t("comments.filterText") + " (*.txt)", I18n.t("exchange.filterMarkdown") + " (*.md)"]
                                : [I18n.t("comments.filterFdf") + " (*.fdf)", I18n.t("comments.filterXfdf") + " (*.xfdf)",
                                   I18n.t("comments.filterJson") + " (*.atlas-comments.json *.json)", I18n.t("exchange.filterMarkdown") + " (*.md)"]
        defaultSuffix: highlights ? "txt" : "fdf" // Windows then changes it with the type chosen
        onAccepted: {
            if (highlights) textType = selectedNameFilter.index
            else commentType = selectedNameFilter.index
            hub.exportTo(selectedFile, scope)
        }
    }
    function exportTo(file, scope) {
        const name = String(file).toLowerCase()
        const names = {}
        for (const kind in CommentTools.kinds) names[kind] = I18n.t(CommentTools.kinds[kind].key)
        comments.exportTo(file, ({ md: "markdown", txt: "text", fdf: "fdf", xfdf: "xfdf" })[name.split(".").pop()] || "json", scope, {
            title: documentTitle, pageCount: view.pageCount, pageLabels: pageLabels, kindNames: names,
            pageHeading: I18n.t("comments.page", "%1"), withText: copyAllowed
        })
    }

    // ---- the menu of one comment (Foxit's order)
    function openMenu(id, from, x, y) {
        const about = annotations.info(id)
        if (about.id === undefined) return
        menu.about = about
        menu.popup(from, x, y)
    }
    function setAsDefault(about) {
        const style = CommentTools.kind(about.kind).style
        if (style.length === 0) return
        const info = annotations.selectionInfo
        preferences.setToolStyle(style, info.count === 1 ? { color: info.color, width: info.width, opacity: info.opacity, fontSize: info.fontSize,
                                                           fill: info.fill, dash: info.dash }
                                                         : { color: about.color })
        say(I18n.t("comment.defaultSet"))
    }
    AtlasMenu {
        id: menu
        property var about: ({})
        readonly property bool isMark: CommentTools.kinds[about.kind] !== undefined
                                       && ["highlight", "underline", "strikeout", "squiggly"].indexOf(about.kind) >= 0
        AtlasMenuItem {
            applies: menu.about.editable === true && (CommentTools.isTyped(menu.about.kind) || (menu.about.replyTo || "").length > 0)
            iconName: "edit"
            text: I18n.t("comment.editText")
            onTriggered: {
                if ((menu.about.replyTo || "").length === 0) { hub.overlay.openNote(menu.about.id); return }
                preferences.navPanel = "comments"
                hub.panel.edit(menu.about.id)
            }
        }
        AtlasMenuItem {
            applies: annotations.canEdit
            iconName: "arrow_reply"
            text: I18n.t("comment.reply")
            onTriggered: { preferences.navPanel = "comments"; hub.panel.reply(menu.about.id) }
        }
        AtlasMenuItem {
            applies: menu.about.editable === true
            iconName: "delete"
            text: I18n.t("action.delete") + "\tDel"
            onTriggered: { annotations.remove(menu.about.id); hub.view.forceActiveFocus() }
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            applies: menu.isMark
            iconName: "copy"
            text: I18n.t("comment.copyText")
            onTriggered: hub.copyMarkedText(menu.about.id)
        }
        AtlasMenuItem {
            applies: menu.about.editable === true && annotations.canEdit && !menu.isMark && (menu.about.replyTo || "").length === 0
            text: I18n.t("comment.duplicate")
            onTriggered: { hub.view.selectAnnotation(menu.about.id, false); annotations.duplicateSelected(); hub.view.forceActiveFocus() }
        }
        AtlasMenuItem {
            iconName: "comment"
            text: I18n.t("comment.openNote")
            applies: (menu.about.replyTo || "").length === 0 && !CommentTools.isTyped(menu.about.kind)
            onTriggered: { hub.view.selectAnnotation(menu.about.id, true); hub.overlay.openNote(menu.about.id) }
        }
        AtlasMenuItem {
            text: I18n.t("comment.resetNote")
            applies: hub.overlay !== null && hub.overlay.isNoteOpen(menu.about.id || "")
            onTriggered: hub.overlay.resetNote(menu.about.id)
        }
        AtlasMenuItem { text: I18n.t("comments.openNotes"); onTriggered: hub.overlay.openAllNotes(annotations.idsWithText()) }
        AtlasMenuItem {
            text: I18n.t("comments.closeNotes")
            applies: hub.overlay !== null && hub.overlay.openCount > 0
            onTriggered: hub.overlay.closeAllNotes()
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            iconName: "options"
            text: I18n.t("comment.properties")
            applies: (menu.about.replyTo || "").length === 0
            onTriggered: { hub.view.selectAnnotation(menu.about.id, true); preferences.rightPanel = "format" }
        }
        AtlasMenuItem {
            text: I18n.t("comment.setDefault")
            applies: (menu.about.replyTo || "").length === 0 && CommentTools.kind(menu.about.kind).style.length > 0
            onTriggered: { hub.view.selectAnnotation(menu.about.id, false); hub.setAsDefault(menu.about) }
        }
    }
}
