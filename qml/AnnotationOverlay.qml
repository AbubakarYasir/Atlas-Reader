import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import Atlas.Reader

// Everything Atlas lays over the page for comments: the selection's frame and its
// small bar, the bar for selected text, pop-up notes and typed text. The page view
// does the pointer work; nothing here is part of the PDF.
Item {
    id: overlay

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    signal menuRequested(string id, Item from, real x, real y)
    signal markRequested(int tool)
    signal copyTextRequested()
    signal formatRequested()

    readonly property var info: annotations.selectionInfo
    readonly property bool chosen: info.count > 0 && view.selectionFrame.width > 0
    property int tick: 0
    Connections {
        target: overlay.view
        function onSelectionFrameChanged() { ++overlay.tick }
        function onToolChanged() { if (typing.active && [ReaderViewport.TypewriterTool, ReaderViewport.TextboxTool].indexOf(overlay.view.tool) < 0) typing.finish() }
        function onTypingRequested(page, fx, fy, x, y) { overlay.typeAt(page, fx, fy) }
        function onTextboxRequested(page, box) { overlay.typeInBox(page, box) }
    }

    clip: true
    LayoutMirroring.enabled: false        // places on a page are the same in every language
    LayoutMirroring.childrenInherit: true

    // ---------------------------------------------------------- pop-up notes
    ListModel { id: openNotes }
    function noteAt(id) {
        for (let i = 0; i < openNotes.count; ++i) if (openNotes.get(i).annotationId === id) return i
        return -1
    }
    function isNoteOpen(id) { overlay.openCount; return noteAt(id) >= 0 }
    readonly property int openCount: openNotes.count
    function openNote(id) {
        const about = annotations.info(id)
        if (about.id === undefined) return
        if (CommentTools.isTyped(about.kind) && about.editable) { retype(id, about); return }
        if (noteAt(id) < 0) openNotes.append({ annotationId: id })
        const loader = noteItems.itemAt(noteAt(id))
        if (loader && loader.item) Qt.callLater(loader.item.focusText)
    }
    function closeNote(id) { const at = noteAt(id); if (at >= 0) openNotes.remove(at) }
    // Notes with something in them, those nearest the page being read first in a long book.
    function openAllNotes(ids) { for (const id of ids) if (noteAt(id) < 0) openNotes.append({ annotationId: id }) }
    function closeAllNotes() {
        for (let i = 0; i < noteItems.count; ++i) if (noteItems.itemAt(i).item) noteItems.itemAt(i).item.keep()
        openNotes.clear()
    }
    // Everything written so far goes into the comments (before a save).
    function finishWriting() {
        typing.finish()
        for (let i = 0; i < noteItems.count; ++i) if (noteItems.itemAt(i).item) noteItems.itemAt(i).item.keep()
    }
    function resetNote(id) {
        const at = noteAt(id)
        if (at >= 0 && noteItems.itemAt(at).item) noteItems.itemAt(at).item.moved = Qt.point(0, 0)
    }
    Repeater {
        id: noteItems
        model: openNotes
        delegate: Loader {
            id: holder
            required property string annotationId
            anchors.fill: parent
            // Made only for marks on the screen; one being written in stays.
            readonly property rect mark: { overlay.tick; return overlay.view.frameOf(annotationId) }
            readonly property bool near: mark.height > 0 && mark.y < overlay.height && mark.y + mark.height > 0
            property bool wanted: false
            onNearChanged: if (near) wanted = true; else if (!item || !item.activeFocus) wanted = false
            Component.onCompleted: wanted = near
            active: wanted
            sourceComponent: NoteCard {
                view: overlay.view
                annotations: overlay.annotations
                annotationId: holder.annotationId
                tick: overlay.tick
                onCloseRequested: Qt.callLater(overlay.closeNote, holder.annotationId)
                onMenuRequested: (from) => overlay.menuRequested(holder.annotationId, from, 0, from.height)
            }
        }
    }

    function showColors() { selectionBar.showColors = true }   // visual QA
    // --------------------------------------------------------- the selection
    Rectangle {
        visible: overlay.chosen && !typing.active
        x: overlay.view.selectionFrame.x
        y: overlay.view.selectionFrame.y
        width: overlay.view.selectionFrame.width
        height: overlay.view.selectionFrame.height
        color: "transparent"
        border.width: 1
        border.color: Theme.highContrast ? Theme.accent : "#0b4fae"
        Repeater {   // from the top left, going round
            model: overlay.view.selectionResizable ? [[0, 0], [0.5, 0], [1, 0], [1, 0.5], [1, 1], [0.5, 1], [0, 1], [0, 0.5]] : []
            delegate: Rectangle {
                required property var modelData
                x: parent.width * modelData[0] - width / 2
                y: parent.height * modelData[1] - height / 2
                width: Theme.touch ? 12 : 8
                height: width
                radius: width / 2
                color: "#ffffff"
                border.width: 1
                border.color: parent.border.color
            }
        }
    }

    component FloatingBar: Rectangle {
        id: bar
        default property alias content: row.data
        property rect about           // what the bar belongs to
        property bool below: false    // under it first, or over it first
        readonly property real over: about.y - height - Theme.md
        readonly property real under: about.y + about.height + Theme.md
        readonly property bool fitsUnder: under + height + Theme.xs <= overlay.height
        width: row.implicitWidth + 6
        height: row.implicitHeight + 6
        x: Math.max(Theme.xs, Math.min(about.x + (about.width - width) / 2, overlay.width - width - Theme.lg))
        y: Math.max(Theme.xs, Math.min(below ? (fitsUnder ? under : over) : (over >= Theme.xs ? over : under),
                                       overlay.height - height - Theme.xs))
        radius: Theme.radiusSmall
        color: Theme.raised
        border.width: 1
        border.color: Theme.controlBorder
        LayoutMirroring.enabled: I18n.rtl
        LayoutMirroring.childrenInherit: true
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // a near miss does not draw on the page
        Row { id: row; anchors.centerIn: parent; spacing: 2 }
    }
    component BarButton: AtlasIconButton {
        implicitWidth: Theme.touch ? 40 : 28
        implicitHeight: implicitWidth
        iconSize: 16
        cornerRadius: 2
        focusPolicy: Qt.TabFocus      // the page keeps the keyboard: Delete and the arrows still work
    }

    FloatingBar {
        id: selectionBar
        property bool showColors: false
        about: overlay.view.selectionFrame
        // An open note has the place beside the mark; its Format pane has the colours.
        visible: overlay.chosen && !(overlay.info.count === 1 && overlay.isNoteOpen(overlay.annotations.selection[0])) && !overlay.view.drawing && !typing.active && about.y < overlay.height && about.y + about.height > 0
        onVisibleChanged: if (!visible) showColors = false
        Connections { target: overlay.annotations; function onSelectionChanged() { selectionBar.showColors = false } }
        Accessible.role: Accessible.ToolBar
        Accessible.name: I18n.t("comment.bar")

        BarButton {
            visible: !selectionBar.showColors && overlay.info.markup === true
            iconName: "copy"
            text: I18n.t("comment.copyText")
            onClicked: overlay.copyTextRequested()
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.count === 1
            iconName: CommentTools.isTyped(overlay.info.kind) ? "edit" : "comment"
            text: CommentTools.isTyped(overlay.info.kind) ? I18n.t("comment.editText") : I18n.t("comment.openNote")
            onClicked: overlay.openNote(overlay.annotations.selection[0])
        }
        BarButton {
            id: colorButton
            visible: !selectionBar.showColors && overlay.info.editable === true
            iconName: "color"
            text: I18n.t("comment.color")
            onClicked: selectionBar.showColors = true
            Rectangle {
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 3 }
                width: 16; height: 3
                color: overlay.info.color !== undefined ? overlay.info.color : "transparent"
            }
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.editable === true
            iconName: "options"
            text: I18n.t("comment.format")
            onClicked: overlay.formatRequested()
        }
        ColorSwatches {
            visible: selectionBar.showColors
            swatchFocus: Qt.TabFocus
            current: overlay.info.color !== undefined ? overlay.info.color : "transparent"
            onPicked: (value) => { overlay.annotations.styleSelected({ color: value }); selectionBar.showColors = false }
        }
    }

    // ---- selected text: clear of the lines, so they can still be read
    FloatingBar {
        about: overlay.view.textSelectionFrame
        below: true
        visible: overlay.view.tool === ReaderViewport.SelectTool && overlay.view.selectedText.length > 0 && !overlay.view.selectingText
                 && about.height > 0 && about.y < overlay.height && about.y + about.height > 0
        Accessible.role: Accessible.ToolBar
        Accessible.name: I18n.t("comment.textBar")
        BarButton { iconName: "copy"; text: I18n.t("action.copy"); shortcutHint: "Ctrl+C"; onClicked: overlay.view.copySelection() }
        Repeater {
            model: [ReaderViewport.HighlightTool, ReaderViewport.UnderlineTool, ReaderViewport.StrikeoutTool]
            delegate: BarButton {
                required property int modelData
                readonly property var entry: CommentTools.entry(modelData)
                enabled: overlay.annotations.canEdit
                iconName: entry.icon
                text: I18n.t(entry.key)
                shortcutHint: entry.keys
                onClicked: overlay.markRequested(modelData)
            }
        }
    }

    // ------------------------------------------------------------ typed text
    function typeAt(page, fx, fy) {
        typing.finish()
        const style = preferences.toolStyles.typewriter
        typing.start("", page, Qt.rect(fx, fy, 0, 0), 0, "", style.fontSize, style.color)
    }
    function typeInBox(page, box) {
        typing.finish()
        const style = preferences.toolStyles.textbox
        typing.start("", page, box, style.width, "", style.fontSize, style.color)
    }
    function retype(id, about) {
        typing.finish()
        typing.start(id, about.page, about.box, about.kind === "textbox" ? about.width : 0, about.contents, about.fontSize, about.color)
    }
    TextArea {
        id: typing
        ContextMenu.menu: AtlasTextMenu { id: typingMenu; editor: typing }
        property bool active: false
        property string target: ""      // the text being changed, or "" for new text
        property int page: 0
        property rect box               // page fractions; only its corner for new typewriter text
        property real line: 0           // of a text box, in points; 0 for the typewriter
        property real points: 9
        readonly property real scale100: overlay.view.zoom * 96 / 72   // pixels for one point
        readonly property rect place: { overlay.tick; return overlay.view.placeOf(page, box) }
        readonly property bool turned: overlay.view.rotation % 180 !== 0
        readonly property real boxWidth: turned ? place.height : place.width
        readonly property real boxHeight: turned ? place.width : place.height
        readonly property rect pageFrame: { overlay.tick; return overlay.view.pageFrame(page) }
        readonly property bool rtl: /^[^A-Za-z\u00C0-\u024F]*[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFC]/.test(text)

        function start(id, onPage, at, lineWidth, words, size, ink) {
            target = id; page = onPage; box = at; line = lineWidth; points = size; color = ink
            text = words
            active = true
            forceActiveFocus()
            cursorPosition = length
        }
        function finish() {
            if (!active) return
            active = false
            if (target.length > 0) { if (text.trim().length > 0) overlay.view.retype(target, text, 0) }
            else if (text.trim().length > 0) overlay.typed(page, box, line > 0, text, points)
            text = ""
        }
        visible: active
        // The words, not the box, start where the page was clicked, so they stay put when typing ends.
        x: line > 0 ? place.x : place.x - (rtl && target.length === 0 ? width - rightPadding : leftPadding)
        y: place.y
        // The longest line sets the width; the box wraps only at the page's edge.
        // Its own implicitWidth is the wrapped width, which broke pasted words.
        width: line > 0 ? Math.max(font.pixelSize, boxWidth)
             : Math.max(font.pixelSize * 3, Math.min(ruler.implicitWidth + leftPadding + rightPadding + font.pixelSize, rtl && target.length === 0
                        ? place.x - pageFrame.x : pageFrame.x + pageFrame.width - place.x))
        height: line > 0 ? Math.max(implicitHeight, boxHeight) : implicitHeight
        padding: line > 0 ? (line + 2) * scale100 : Math.max(1, scale100)
        wrapMode: TextEdit.Wrap
        Text {
            id: ruler
            visible: false
            textFormat: Text.PlainText
            text: typing.text + typing.preeditText
            font: typing.font
        }
        selectByMouse: true
        horizontalAlignment: rtl ? TextEdit.AlignRight : TextEdit.AlignLeft
        font.family: "Segoe UI"
        font.pixelSize: Math.max(1, Math.round(points * scale100))
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        Accessible.name: I18n.t(line > 0 ? "comment.textbox" : "comment.typedText")
        // White under words that are being changed: the old ones are still on the page.
        background: Rectangle {
            color: typing.target.length > 0 ? Theme.readingPaper[preferences.readingColors] : "transparent"
            border.width: 1
            border.color: "#0b4fae"
        }
        onActiveFocusChanged: if (!activeFocus && !typingMenu.visible) finish()
        Keys.onEscapePressed: { finish(); overlay.view.tool = ReaderViewport.HandTool; overlay.view.forceActiveFocus() }
    }
    signal typed(int page, rect box, bool framed, string text, real points)

    // ------------------------------------------------- who wrote it, on hover
    Item {
        id: hover
        readonly property string id: overlay.view.hoveredAnnotation
        property var about: ({})
        readonly property rect mark: { overlay.tick; return overlay.view.frameOf(id) }
        onIdChanged: about = id.length > 0 ? overlay.annotations.info(id) : ({})
        x: mark.x; y: mark.y; width: mark.width; height: mark.height
        readonly property string words: [about.author || "", CommentTools.isTyped(about.kind) ? "" : (about.contents || "")].filter(s => s.length > 0).join("\n")
        ToolTip {
            visible: hover.words.length > 0 && hover.id.length > 0 && !overlay.view.drawing && !overlay.chosen && !overlay.isNoteOpen(hover.id)
            delay: 600
            contentWidth: Math.min(implicitContentWidth, 320)
            text: I18n.content(hover.words.length > 300 ? hover.words.slice(0, 300) + "…" : hover.words)
        }
    }
}
