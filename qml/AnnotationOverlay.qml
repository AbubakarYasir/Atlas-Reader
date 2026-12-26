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
    property string sourcePath: ""      // of the PDF: where its notes were left is kept by it
    signal menuRequested(string id, Item from, real x, real y)
    signal markRequested(int tool, string color, bool write)  // color "": the tool's own; write: opens its note
    signal copyTextRequested()
    signal formatRequested()

    readonly property var info: annotations.selectionInfo
    readonly property bool chosen: info.count > 0 && view.selectionFrame.width > 0
    property int tick: 0
    Connections {
        target: overlay.view
        function onSelectionFrameChanged() { ++overlay.tick }
        function onToolChanged() { if (typing.active && [ReaderViewport.TypewriterTool, ReaderViewport.TextboxTool, ReaderViewport.CalloutTool].indexOf(overlay.view.tool) < 0) typing.finish() }
        function onTypingRequested(page, fx, fy, x, y) { overlay.typeNew("typewriter", page, Qt.rect(fx, fy, 0, 0), Qt.point(0, 0)) }
        function onTextboxRequested(page, box) { overlay.typeNew("textbox", page, box, Qt.point(0, 0)) }
        function onCalloutRequested(page, box, tip) { overlay.typeNew("callout", page, box, tip) }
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
        finishWriting()
        openNotes.clear()
    }
    // Everything written so far goes into the comments.
    function finishWriting() {
        typing.finish()
        for (let i = 0; i < noteItems.count; ++i) {
            const card = noteItems.itemAt(i).item
            if (card) card.keep()
        }
    }
    function resetNote(id) {
        const at = noteAt(id)
        const card = at >= 0 ? noteItems.itemAt(at).item : null
        if (!card) return
        card.moved = Qt.point(0, 0)
        card.placed()
    }
    function isInView(place) { return place.height > 0 && place.y < height && place.y + place.height > 0 }
    Repeater {
        id: noteItems
        model: openNotes
        delegate: Loader {
            id: holder
            required property string annotationId
            anchors.fill: parent
            // Made only for marks on the screen; one being written in stays.
            readonly property rect mark: { overlay.tick; return overlay.view.frameOf(annotationId) }
            readonly property int page: overlay.annotations.info(annotationId).page ?? -1
            readonly property rect pageAt: { overlay.tick; return overlay.view.pageFrame(page) }
            readonly property bool near: overlay.isInView(mark) || (preferences.notesFollow && overlay.isInView(pageAt))
            property bool wanted: false
            onNearChanged: if (near) wanted = true; else if (!item || !item.writing) wanted = false
            Component.onCompleted: wanted = near
            active: wanted
            sourceComponent: NoteCard {
                view: overlay.view
                annotations: overlay.annotations
                annotationId: holder.annotationId
                tick: overlay.tick
                shown: holder.near
                Component.onCompleted: {
                    const place = preferences.notePlaces(overlay.sourcePath)[holder.annotationId]
                    if (!place) return
                    moved = Qt.point(place.x, place.y)
                    chosen = Qt.size(place.width, place.height)
                }
                onPlaced: preferences.saveNotePlace(overlay.sourcePath, holder.annotationId, Qt.rect(moved.x, moved.y, chosen.width, chosen.height))
                onCloseRequested: Qt.callLater(overlay.closeNote, holder.annotationId)
                onMenuRequested: (from) => overlay.menuRequested(holder.annotationId, from, 0, from.height)
                onReplyMenuRequested: (id, from) => overlay.menuRequested(id, from, 0, from.height)
            }
        }
    }

    function showColors() { selectionBar.showColors = true }   // visual QA
    // --------------------------------------------------------- the selection
    readonly property color edge: Theme.pageSelection[Theme.pageColors]
    component Handle: Rectangle {
        width: Theme.touch ? 12 : 8
        height: width
        radius: width / 2
        color: "#ffffff"
        border.width: 1
        border.color: overlay.edge
    }
    Repeater {   // round each line of a mark, each one of several
        model: overlay.chosen && !typing.active ? overlay.view.selectionOutlines : []
        delegate: Rectangle {
            required property rect modelData
            x: modelData.x - 1
            y: modelData.y - 1
            width: modelData.width + 2
            height: modelData.height + 2
            rotation: overlay.view.selectionTurn
            antialiasing: rotation !== 0
            color: "transparent"
            border.width: 1
            border.color: overlay.edge
        }
    }
    Rectangle {
        visible: overlay.chosen && !typing.active && (overlay.view.selectionResizable || overlay.view.selectionTurnable)
        rotation: overlay.view.selectionTurn
        x: overlay.view.selectionFrame.x
        y: overlay.view.selectionFrame.y
        width: overlay.view.selectionFrame.width
        height: overlay.view.selectionFrame.height
        color: "transparent"
        border.width: overlay.info.count > 1 ? 1 : 0   // one alone has its outline already
        border.color: overlay.edge
        Rectangle {   // to the handle that turns it (22 above: ReaderViewportInk.cpp)
            visible: overlay.view.selectionTurnable
            anchors.horizontalCenter: parent.horizontalCenter
            y: -22
            width: 1
            height: 22
            color: overlay.edge
        }
        Handle {
            visible: overlay.view.selectionTurnable
            x: (parent.width - width) / 2
            y: -22 - height / 2
        }
        Repeater {   // from the top left, going round
            model: !overlay.view.selectionResizable ? [] : [[0, 0], [0.5, 0], [1, 0], [1, 0.5], [1, 1], [0.5, 1], [0, 1], [0, 0.5]]
            delegate: Handle {
                required property var modelData
                x: parent.width * modelData[0] - width / 2
                y: parent.height * modelData[1] - height / 2
            }
        }
    }
    Repeater {   // the one the others are lined up with
        model: overlay.chosen && !typing.active && overlay.view.selectionLead.width + overlay.view.selectionLead.height > 0 ? [[0, 0], [1, 0], [1, 1], [0, 1]] : []
        delegate: Handle {
            required property var modelData
            readonly property rect lead: overlay.view.selectionLead
            x: lead.x + lead.width * modelData[0] - width / 2
            y: lead.y + lead.height * modelData[1] - height / 2
            color: overlay.edge
            border.color: "#ffffff"
        }
    }
    Repeater {   // a line's ends, a polygon's corners, a callout's tip, the ends of a mark
        model: overlay.chosen && !typing.active ? overlay.view.selectionGrips : []
        delegate: Handle {
            required property point modelData
            x: modelData.x - width / 2
            y: modelData.y - height / 2
            color: overlay.edge
            border.color: "#ffffff"
        }
    }

    Label {   // how far it is turned, while it is being turned
        visible: overlay.view.turning
        x: overlay.view.selectionFrame.x + (overlay.view.selectionFrame.width - width) / 2
        y: overlay.view.selectionFrame.y + (overlay.view.selectionFrame.height - height) / 2
        text: I18n.ltr(overlay.view.turnedTo + "°")
        color: Theme.ink
        font.pixelSize: Theme.fontCaption
        padding: Theme.xs
        background: Rectangle { color: Theme.raised; radius: Theme.radiusSmall; border.width: 1; border.color: Theme.controlBorder }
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
        cornerRadius: Theme.radiusSmall
        focusPolicy: Qt.TabFocus      // the page keeps the keyboard: Delete and the arrows still work
    }

    FloatingBar {
        id: selectionBar
        property bool showColors: false
        // Over the handle that turns the selection, not on it.
        about: {
            const f = overlay.view.selectionFrame
            return overlay.view.selectionTurnable ? Qt.rect(f.x, f.y - 26, f.width, f.height + 26) : f
        }
        // An open note has the place beside the mark; its Format pane has the colours.
        visible: preferences.commentBar && overlay.chosen && !(overlay.info.count === 1 && overlay.isNoteOpen(overlay.annotations.selection[0])) && !overlay.view.drawing && !overlay.view.turning && !typing.active && about.y < overlay.height && about.y + about.height > 0
        onVisibleChanged: if (!visible) showColors = false
        Connections { target: overlay.annotations; function onSelectionChanged() { selectionBar.showColors = false } }
        Accessible.role: Accessible.ToolBar
        Accessible.name: I18n.t("comment.bar")

        BarButton {
            visible: !selectionBar.showColors && overlay.info.onWords === true
            iconName: "copy"
            text: I18n.t("comment.copyText")
            onClicked: overlay.copyTextRequested()
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.count === 1
            iconName: CommentTools.isTyped(overlay.info.kind) ? "edit" : "comment"
            text: CommentTools.isTyped(overlay.info.kind) ? I18n.t("comment.editText") : I18n.t("comment.openNote")
            shortcutHint: "Shift+O"
            onClicked: overlay.openNote(overlay.annotations.selection[0])
        }
        BarButton {
            id: colorButton
            visible: !selectionBar.showColors && overlay.info.editable === true
            iconName: "color"
            text: I18n.t("comment.color")
            shortcutHint: "Shift+L"
            onClicked: {
                const byKey = activeFocus
                selectionBar.showColors = true
                if (byKey) Qt.callLater(() => colorSwatches.nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason))
            }
            Rectangle {
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 3 }
                width: 16; height: 3
                color: overlay.info.color !== undefined ? overlay.info.color : "transparent"
            }
        }
        Repeater {
            model: [{ by: -1, icon: "font_decrease", key: "comment.smallerText" }, { by: 1, icon: "font_increase", key: "comment.largerText" }]
            delegate: BarButton {
                required property var modelData
                readonly property real size: CommentTools.isTyped(overlay.info.kind) ? overlay.info.fontSize || 0 : 0
                visible: !selectionBar.showColors && size > 0 && overlay.info.editable === true
                enabled: CommentTools.nextFontSize(size, modelData.by) !== size
                iconName: modelData.icon
                text: I18n.t(modelData.key)
                onClicked: overlay.view.styleText({ fontSize: CommentTools.nextFontSize(size, modelData.by) })
            }
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.editable === true && overlay.info.count > 1 && overlay.info.kind === "ink" && overlay.info.page >= 0
            iconName: "shape_union"
            text: I18n.t("comment.combine")
            onClicked: overlay.annotations.combineSelected()
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.editable === true
            iconName: "options"
            text: I18n.t("comment.format")
            onClicked: overlay.formatRequested()
        }
        BarButton {
            visible: !selectionBar.showColors && overlay.info.removable === true
            iconName: "delete"
            text: I18n.t("action.delete")
            shortcutHint: "Del"
            onClicked: { overlay.annotations.removeSelected(); overlay.view.forceActiveFocus() }
        }
        ColorSwatches {
            id: colorSwatches
            withKeys: true
            name: I18n.t("comment.color")
            function leave() {
                const byKey = overlay.Window.activeFocusItem !== overlay.view
                selectionBar.showColors = false
                if (byKey) Qt.callLater(() => colorButton.forceActiveFocus(Qt.TabFocusReason))
            }
            visible: selectionBar.showColors
            Keys.onEscapePressed: leave()
            swatchFocus: Qt.TabFocus
            current: overlay.info.color !== undefined ? overlay.info.color : "transparent"
            onPicked: (value) => { overlay.annotations.styleSelected({ color: value }); leave() }
        }
    }

    // ---- selected text: clear of the lines, so they can still be read
    FloatingBar {
        about: overlay.view.textSelectionFrame
        below: true
        visible: preferences.textBar && (overlay.view.tool === ReaderViewport.SelectTool || overlay.view.tool === ReaderViewport.HandTool) && overlay.view.selectedText.length > 0 && !overlay.view.selectingText
                 && about.height > 0 && about.y < overlay.height && about.y + about.height > 0
        Accessible.role: Accessible.ToolBar
        Accessible.name: I18n.t("comment.textBar")
        BarButton { iconName: "copy"; text: I18n.t("action.copy"); shortcutHint: "Ctrl+C"; onClicked: overlay.view.copySelection() }
        component MarkButton: BarButton {
            required property int modelData
            readonly property var entry: CommentTools.entry(modelData)
            enabled: overlay.annotations.canEdit
            iconName: entry.icon
            text: I18n.t(entry.key)
            shortcutHint: entry.keys
            onClicked: overlay.markRequested(modelData, "", false)
        }
        MarkButton { modelData: ReaderViewport.HighlightTool }
        Repeater {   // the same in one click, and the next highlight has the colour too
            model: CommentTools.markColors
            delegate: AbstractButton {
                id: dot
                required property string modelData
                readonly property bool on: Qt.colorEqual(preferences.toolStyles.highlight.color, modelData)
                visible: overlay.width >= (Theme.touch ? 440 : 330)   // beside two open panels the tools have the room
                enabled: overlay.annotations.canEdit
                implicitWidth: Theme.touch ? 32 : 20
                implicitHeight: Theme.touch ? 40 : 28
                focusPolicy: Qt.TabFocus
                hoverEnabled: true
                text: I18n.t("comment.highlightIn", CommentTools.colorName(modelData))
                Accessible.name: text
                Accessible.checkable: true
                Accessible.checked: on
                ToolTip.visible: hovered || visualFocus
                ToolTip.delay: Theme.tipDelay
                ToolTip.text: text
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: overlay.markRequested(ReaderViewport.HighlightTool, modelData, false)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: dot.on ? Theme.controlBorder : dot.hovered ? Theme.hover : "transparent"
                    border.width: Theme.markWidth(dot.visualFocus, dot.on, dot.hovered)
                    border.color: Theme.markColor(dot.visualFocus)
                }
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14; height: 14; radius: 7
                        color: dot.modelData
                        opacity: dot.enabled ? 1 : Theme.greyed
                        border.width: 1
                        border.color: Qt.alpha(Theme.ink, 0.35)
                    }
                }
            }
        }
        Repeater { model: CommentTools.marks.slice(1); delegate: MarkButton {} }
        BarButton {
            enabled: overlay.annotations.canEdit
            iconName: "comment"
            text: I18n.t("comment.highlightNote")
            onClicked: overlay.markRequested(ReaderViewport.HighlightTool, "", true)
        }
    }

    // ------------------------------------------------------------ typed text
    function typeNew(tool, page, box, tip) {
        typing.finish()
        typing.start("", tool, page, box, tip, "", preferences.toolStyles[tool])
    }
    function retype(id, about) {
        typing.finish()
        typing.start(id, about.kind === "freeText" ? "typewriter" : about.kind, about.page, about.box, Qt.point(0, 0), about.contents, about)
    }
    Rectangle {   // from a new callout's box to what it points at, until it is on the page
        id: pointer
        readonly property rect tip: { overlay.tick; return overlay.view.placeOf(typing.page, Qt.rect(typing.tip.x, typing.tip.y, 0, 0)) }
        readonly property real side: tip.x < typing.x ? typing.x : tip.x > typing.x + typing.width ? typing.x + typing.width : typing.x + typing.width / 2
        readonly property real level: side === typing.x + typing.width / 2 ? (tip.y < typing.y ? typing.y : typing.y + typing.height) : typing.y + typing.height / 2
        visible: typing.active && typing.tool === "callout" && typing.target.length === 0
        x: side
        y: level
        width: Math.hypot(tip.x - side, tip.y - level)
        height: 1
        transformOrigin: Item.TopLeft
        rotation: Math.atan2(tip.y - level, tip.x - side) * 180 / Math.PI
        antialiasing: true
        color: overlay.edge
    }
    TextArea {
        id: typing
        ContextMenu.menu: AtlasTextMenu { id: typingMenu; editor: typing }
        property bool active: false
        property string target: ""      // the text being changed, or "" for new text
        property int page: 0
        property rect box               // page fractions; only its corner for new typewriter text
        property string tool: "typewriter"
        property point tip              // what a new callout points at
        property var look: ({})         // of the typed words (AnnotationStyle.h)
        property var changed: ({})      // what Ctrl+B, I and U changed in it
        readonly property bool framed: tool !== "typewriter"
        readonly property real line: framed ? look.width || 0 : 0   // of the box, in points
        readonly property real points: look.fontSize || 9
        readonly property real scale100: overlay.view.zoom * 96 / 72   // pixels for one point
        readonly property rect place: { overlay.tick; return overlay.view.placeOf(page, box) }
        readonly property bool turned: overlay.view.rotation % 180 !== 0
        readonly property real boxWidth: turned ? place.height : place.width
        readonly property real boxHeight: turned ? place.width : place.height
        readonly property rect pageFrame: { overlay.tick; return overlay.view.pageFrame(page) }
        readonly property bool rtl: look.direction ? look.direction === "rtl" : /^[^A-Za-z\u00C0-\u024F]*[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFC]/.test(text)

        function start(id, how, onPage, at, pointsAt, words, style) {
            target = id; tool = how; page = onPage; box = at; tip = pointsAt; look = style; changed = {}
            text = words
            lay()
            active = true
            forceActiveFocus()
            cursorPosition = length
        }
        function lay() { overlay.view.layTyped(textDocument, look) }
        function finish() {
            if (!active) return
            active = false
            if (target.length > 0) { if (text.trim().length > 0) overlay.view.retype(target, text, changed) }
            else if (text.trim().length > 0) overlay.typed(tool, page, box, tip, text, points)
            text = ""
        }
        function toggle(key) {
            const change = { [key]: look[key] !== true }
            look = Object.assign({}, look, change)
            if (target.length > 0) changed = Object.assign({}, changed, change)
            else preferences.setToolStyle(tool, change)
        }
        // Bold, italic and underlined, as in every program one writes in.
        readonly property var styleKeys: ({ [Qt.Key_B]: "bold", [Qt.Key_I]: "italic", [Qt.Key_U]: "underline" })
        Keys.onShortcutOverride: event => event.accepted = event.modifiers === Qt.ControlModifier && styleKeys[event.key] !== undefined
        Keys.onPressed: event => {
            if (event.modifiers !== Qt.ControlModifier || styleKeys[event.key] === undefined) return
            toggle(styleKeys[event.key])
            event.accepted = true
        }
        visible: active
        // The words, not the box, start where the page was clicked, so they stay put when typing ends.
        x: framed ? place.x : place.x - (rtl && target.length === 0 ? width - rightPadding : leftPadding)
        y: place.y
        // The longest line sets the width; the box wraps only at the page's edge.
        // Its own implicitWidth is the wrapped width, which broke pasted words.
        width: framed ? Math.max(font.pixelSize, boxWidth)
             : Math.max(font.pixelSize * 3, Math.min(ruler.implicitWidth + leftPadding + rightPadding + font.pixelSize, rtl && target.length === 0
                        ? place.x - pageFrame.x : pageFrame.x + pageFrame.width - place.x))
        height: framed ? Math.max(implicitHeight, boxHeight) : implicitHeight
        padding: framed ? (line + 2) * scale100 : Math.max(1, scale100)
        wrapMode: TextEdit.Wrap
        Text {
            id: ruler
            visible: false
            textFormat: Text.PlainText
            text: typing.text + typing.preeditText
            font: typing.font
        }
        selectByMouse: true
        opacity: look.opacity === undefined ? 1 : look.opacity
        horizontalAlignment: look.align === "center" ? TextEdit.AlignHCenter : look.align === "justify" ? TextEdit.AlignJustify
                           : look.align === "right" || rtl && look.align !== "left" ? TextEdit.AlignRight : TextEdit.AlignLeft
        color: overlay.view.shownColor(look.color || "#000000", Theme.pageColors)
        font.family: look.family || "Segoe UI"
        font.bold: look.bold === true
        font.italic: look.italic === true
        font.underline: look.underline === true
        font.strikeout: look.strikeout === true
        font.pixelSize: Math.max(1, Math.round(points * scale100))
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        Accessible.name: I18n.t(framed ? "comment." + tool : "comment.typedText")
        // White under words that are being changed: the old ones are still on the page.
        background: Rectangle {
            color: typing.look.fill !== undefined && typing.look.fill.a > 0 ? overlay.view.shownColor(typing.look.fill, Theme.pageColors) : typing.target.length > 0 ? Theme.readingPaper[Theme.pageColors] : "transparent"
            border.width: 1
            border.color: overlay.edge
        }
        onActiveFocusChanged: if (!activeFocus && !typingMenu.visible) finish()
        Keys.onEscapePressed: { finish(); overlay.view.tool = ReaderViewport.HandTool; overlay.view.forceActiveFocus() }
    }
    signal typed(string tool, int page, rect box, point tip, string text, real points)

    // ---------------- what it is, who wrote it and its words, under the pointer or reached with Tab
    function commentTip(about) {
        const words = CommentTools.isTyped(about.kind) ? "" : about.contents || ""
        return [I18n.t(CommentTools.kind(about.kind).key), I18n.content(about.author || ""), I18n.content(words.length > 300 ? words.slice(0, 300) + "…" : words)]
            .filter(line => line.length > 0).join("\n")
    }
    Item {
        id: hover
        readonly property bool byKey: overlay.view.focusedAnnotation.length > 0 && overlay.view.activeFocus
        readonly property string id: byKey ? overlay.view.focusedAnnotation : overlay.view.hoveredAnnotation
        property var about: ({})
        readonly property rect mark: { overlay.tick; return overlay.view.frameOf(id) }
        onIdChanged: about = id.length > 0 ? overlay.annotations.info(id) : ({})
        x: mark.x; y: mark.y; width: mark.width; height: mark.height
        AtlasToolTip {
            // Under the comment for the keyboard: over it is its small bar.
            y: hover.byKey ? hover.height + Theme.sm : -implicitHeight - Theme.xs
            // Not under a pencil or eraser, where it would hide the page, as in Foxit.
            readonly property bool looking: [ReaderViewport.HandTool, ReaderViewport.SelectTool, ReaderViewport.SelectAnnotationTool].includes(overlay.view.tool)
            visible: hover.id.length > 0 && hover.about.kind !== undefined && (looking || hover.byKey) && !overlay.view.drawing && (hover.byKey || !overlay.chosen) && !overlay.isNoteOpen(hover.id)
            text: hover.about.kind !== undefined ? overlay.commentTip(hover.about) : ""
        }
    }
}
