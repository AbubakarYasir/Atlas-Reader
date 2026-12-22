import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Shapes

// A comment's pop-up note: at the page's edge, joined to its mark by a band of the
// mark's colour (FOXIT_PARITY §3.8.1). The text is kept when it loses the keyboard,
// after a pause in typing, and when the note closes. A reply is sent with Enter, before a
// save and when the note closes, not when the keyboard goes elsewhere for a moment.
Item {
    id: note

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    required property string annotationId
    property int tick: 0                // changes whenever the page moves
    property point moved: Qt.point(0, 0) // where the reader dragged it to, from its own place
    property var info: ({})
    property size chosen: Qt.size(0, 0) // as the reader dragged it; 0: as wide as last time, as high as its text
    property var replies: []
    signal closeRequested()
    signal placed()                     // moved or sized by the reader
    signal menuRequested(Item from)
    signal replyMenuRequested(string id, Item from)

    readonly property rect mark: { tick; return view.frameOf(annotationId) }
    readonly property rect page: { tick; return info.page !== undefined ? view.pageFrame(info.page) : Qt.rect(0, 0, 0, 0) }
    property bool shown: true
    readonly property color tint: info.color !== undefined ? info.color : Theme.line

    function read() {
        info = annotations.info(annotationId)
        const now = annotations.repliesTo(annotationId)
        if (JSON.stringify(now) !== JSON.stringify(replies)) replies = now
    }
    readonly property bool writing: area.activeFocus || newReply.activeFocus || newReply.text.length > 0 || answering !== null
    property Item answering: null       // the reply whose words are being changed
    function focusText() { area.forceActiveFocus(); area.cursorPosition = area.length }
    function keep() {
        pause.stop()
        if (info.editable && area.text !== info.contents) annotations.setContents(annotationId, area.text)
        if (answering) answering.keep()
    }
    function finish() { keep(); newReply.send() }
    function close() { finish(); closeRequested() }
    // The line being written stays in sight in a long talk.
    function reveal(item, line) {
        const top = item.mapToItem(talk, 0, line.y).y
        const pane = scroll.contentItem
        if (top < pane.contentY) pane.contentY = top
        else if (top + line.height > pane.contentY + pane.height) pane.contentY = top + line.height - pane.height
    }

    visible: shown && info.id !== undefined
    Component.onCompleted: { read(); area.text = info.contents || "" }
    Component.onDestruction: finish()
    Connections {
        target: note.annotations
        function onChanged() {
            note.read()
            if (note.info.id === undefined) note.closeRequested()
            else if (!area.activeFocus || !pause.running) { if (area.text !== note.info.contents) area.text = note.info.contents }
        }
    }

    // ---- the band
    Shape {
        anchors.fill: parent
        visible: !Theme.highContrast
        ShapePath {
            strokeWidth: 0
            strokeColor: "transparent"
            fillColor: Qt.alpha(note.tint, 0.28)
            startX: card.bandFrom; startY: note.mark.y
            PathLine { x: card.bandTo; y: card.y + 2 }
            PathLine { x: card.bandTo; y: card.y + header.height }
            PathLine { x: card.bandFrom; y: note.mark.y + note.mark.height }
        }
    }

    Rectangle {
        id: card
        readonly property real homeX: {
            // Just outside the page's edge when there is room, else inside the view.
            const edge = note.page.x + note.page.width + Theme.sm
            return Math.max(Theme.xs, Math.min(edge, note.width - width - Theme.sm))
        }
        readonly property bool covers: homeX < note.mark.x + note.mark.width && homeX + width > note.mark.x
        readonly property real homeY: covers ? (note.mark.y + note.mark.height + Theme.xl + height <= note.height
                                                ? note.mark.y + note.mark.height + Theme.xl : note.mark.y - height - Theme.xl)
                                             : note.mark.y
        readonly property bool leftward: x + width / 2 < note.mark.x + note.mark.width / 2
        readonly property real bandFrom: leftward ? note.mark.x : note.mark.x + note.mark.width
        readonly property real bandTo: leftward ? x + width - 1 : x + 1
        x: Math.max(Theme.xs, Math.min(homeX + note.moved.x, note.width - width - Theme.xs))
        y: Math.max(Theme.xs, Math.min(homeY + note.moved.y, note.height - height - Theme.xs))
        width: Math.max(180, Math.min(note.chosen.width || preferences.noteWidth, note.width - Theme.xs * 2))
        height: Math.max(header.height + 48, Math.min(note.chosen.height || header.height + Math.max(72, Math.min(Math.ceil(talk.implicitHeight), 280)) + scroll.anchors.margins * 2 + 1,
                                                      note.height - Theme.xs * 2))
        color: Theme.raised
        border.width: area.activeFocus ? Theme.fieldFocusLine : 1
        border.color: area.activeFocus ? Theme.focusRing : Theme.controlBorder
        radius: Theme.radiusSmall
        LayoutMirroring.enabled: I18n.rtl
        LayoutMirroring.childrenInherit: true
        Accessible.role: Accessible.Grouping
        Accessible.name: I18n.t(CommentTools.kind(note.info.kind).key)

        Item {
            id: header
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 1 }
            height: Math.max(28, names.implicitHeight + Theme.xs * 2)
            Rectangle {   // the mark's own colour
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 3
                color: note.tint
            }
            RowLayout {
                anchors.fill: parent
                anchors.topMargin: 3
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: 2
                spacing: 0
                Label {
                    id: names
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: I18n.content(note.info.author || I18n.t(CommentTools.kind(note.info.kind).key))
                    color: Theme.ink
                    elide: Text.ElideRight
                    font.family: I18n.contentFamily(text)
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.DemiBold
                }
                Label {
                    text: CommentTools.dateText(note.info.modified || note.info.created || "")
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                    Layout.leftMargin: Theme.sm
                    Layout.rightMargin: Theme.xs
                }
                AtlasIconButton {
                    id: moreButton
                    implicitWidth: 24; implicitHeight: 24; iconSize: 14; cornerRadius: Theme.radiusSmall
                    iconName: "more_horizontal"
                    text: I18n.t("action.more")
                    onClicked: { note.keep(); note.menuRequested(moreButton) }
                }
                AtlasIconButton {
                    implicitWidth: 24; implicitHeight: 24; iconSize: 12; cornerRadius: Theme.radiusSmall
                    iconName: "dismiss"
                    text: I18n.t("action.close")
                    onClicked: { note.close(); note.view.forceActiveFocus() }
                }
            }
            DragHandler {
                target: null
                property point from
                onActiveChanged: if (active) from = Qt.point(card.x - card.homeX, card.y - card.homeY); else note.placed()
                onTranslationChanged: if (active) note.moved = Qt.point(from.x + translation.x, from.y + translation.y)
            }
            HoverHandler { cursorShape: Qt.SizeAllCursor }
        }
        AtlasScrollView {
            id: scroll
            anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; margins: 2 }
            ColumnLayout {
                id: talk
                // Beside the scroll bar, not under it.
                readonly property real bar: scroll.ScrollBar.vertical.visible ? scroll.ScrollBar.vertical.width : 0
                x: scroll.mirrored ? bar : 0
                width: scroll.availableWidth - bar
                spacing: 0
                TextArea {
                    id: area
                    Layout.fillWidth: true
                    ContextMenu.menu: AtlasTextMenu { id: areaMenu; editor: area }
                    leftPadding: Theme.sm
                    rightPadding: Theme.sm
                    topPadding: Theme.xs
                    bottomPadding: Theme.sm
                    readOnly: !note.info.editable || note.annotations.status === "saving"
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    placeholderText: readOnly ? "" : I18n.t("comment.writeHere")
                    placeholderTextColor: Theme.muted
                    font.family: preferences.noteFont || I18n.contentFamily(text) || I18n.uiFamily
                    font.pixelSize: preferences.noteTextSize
                    background: null
                    Accessible.name: I18n.t("comment.noteText")
                    onTextChanged: if (activeFocus) pause.restart()
                    onCursorRectangleChanged: if (activeFocus) note.reveal(area, cursorRectangle)
                    onActiveFocusChanged: if (!activeFocus) note.keep()
                    Keys.onEscapePressed: { note.close(); note.view.forceActiveFocus() }
                }
                Repeater {   // the talk about it, oldest first
                    model: note.replies
                    delegate: ColumnLayout {
                        id: answer
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 0
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.spacing }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.sm
                            Layout.rightMargin: Theme.xs
                            Layout.topMargin: Theme.xs
                            spacing: Theme.xs
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: I18n.content(answer.modelData.author || I18n.t("comments.reply"))
                                color: Theme.ink
                                elide: Text.ElideRight
                                font.family: I18n.contentFamily(text)
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.DemiBold
                            }
                            Label {
                                text: CommentTools.dateText(answer.modelData.modified || answer.modelData.created || "")
                                color: Theme.muted
                                font.pixelSize: Theme.fontCaption
                            }
                            AtlasIconButton {
                                id: answerMore
                                implicitWidth: 22; implicitHeight: 22; iconSize: 14; cornerRadius: Theme.radiusSmall
                                iconName: "more_horizontal"
                                text: I18n.t("action.more")
                                onClicked: { note.forceActiveFocus(); note.replyMenuRequested(answer.modelData.id, answerMore) }
                            }
                        }
                        TextArea {
                            id: answerText
                            Layout.fillWidth: true
                            ContextMenu.menu: AtlasTextMenu { id: answerMenu; editor: answerText }
                            leftPadding: Theme.sm
                            rightPadding: Theme.sm
                            topPadding: 0
                            bottomPadding: Theme.xs
                            text: answer.modelData.contents
                            readOnly: !answer.modelData.editable || note.annotations.status === "saving"
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            color: Theme.ink
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.accentText
                            font.family: preferences.noteFont || I18n.contentFamily(text) || I18n.uiFamily
                            font.pixelSize: preferences.noteTextSize
                            background: null
                            Accessible.name: I18n.t("comments.reply")
                            function keep() { if (!readOnly && text !== answer.modelData.contents) note.annotations.setContents(answer.modelData.id, text) }
                            onCursorRectangleChanged: if (activeFocus) note.reveal(answerText, cursorRectangle)
                            onActiveFocusChanged: {
                                if (activeFocus) note.answering = answerText
                                else if (!answerMenu.visible) {
                                    if (note.answering === answerText) note.answering = null
                                    keep()
                                }
                            }
                            Component.onDestruction: keep()
                            Keys.onEscapePressed: { note.close(); note.view.forceActiveFocus() }
                        }
                    }
                }
                TextArea {   // Ctrl+Enter sends it, as in the panel
                    id: newReply
                    Layout.fillWidth: true
                    Layout.margins: Theme.xs
                    visible: note.annotations.canEdit && (note.replies.length > 0 || area.text.length > 0)
                    placeholderText: I18n.t("comment.writeReply")
                    Accessible.name: placeholderText
                    Accessible.description: I18n.t("comment.sendKey")
                    ContextMenu.menu: AtlasTextMenu { id: replyMenu; editor: newReply }
                    padding: Theme.sm
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    placeholderTextColor: Theme.muted
                    background: Rectangle {
                        radius: Theme.radiusSmall
                        color: Theme.raised
                        border.width: newReply.activeFocus ? Theme.fieldFocusLine : 1
                        border.color: newReply.activeFocus ? Theme.focusRing : Theme.controlBorder
                    }
                    font.family: preferences.noteFont || I18n.contentFamily(text) || I18n.uiFamily
                    font.pixelSize: preferences.noteTextSize
                    function send() {
                        if (text.trim().length > 0 && note.annotations.reply(note.annotationId, text).length > 0) text = ""
                    }
                    onCursorRectangleChanged: if (activeFocus) note.reveal(newReply, cursorRectangle)
                    onActiveFocusChanged: if (activeFocus) note.reveal(newReply, Qt.rect(0, 0, width, height))
                    Keys.onPressed: (event) => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier)) { event.accepted = true; send() }
                    }
                    Keys.onEscapePressed: { note.close(); note.view.forceActiveFocus() }
                }
            }
        }
        Repeater {   // its lower corners make it larger or smaller
            model: [false, true]
            delegate: Item {
                id: grip
                required property bool modelData   // the right one
                width: 14
                height: 14
                x: modelData ? card.width - width : 0
                y: card.height - height
                HoverHandler { cursorShape: grip.modelData ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor }
                DragHandler {
                    target: null
                    property rect from
                    onActiveChanged: {
                        if (active) from = Qt.rect(card.x, card.y, card.width, card.height)
                        else {
                            preferences.noteWidth = card.width   // the next ones begin so
                            note.placed()
                        }
                    }
                    onTranslationChanged: {
                        if (!active) return
                        const wide = Math.max(180, from.width + (grip.modelData ? translation.x : -translation.x))
                        note.chosen = Qt.size(wide, Math.max(header.height + 48, from.height + translation.y))
                        // The corner across stays where it is.
                        note.moved = Qt.point((grip.modelData ? from.x : from.x + from.width - wide) - card.homeX, from.y - card.homeY)
                    }
                }
            }
        }
        Timer { id: pause; interval: 2000; onTriggered: note.keep() }
    }
}
