import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Shapes

// A comment's pop-up note: at the page's edge, joined to its mark by a band of the
// mark's colour (FOXIT_PARITY §3.8.1). The text is kept when it loses the keyboard,
// after a pause in typing, and when the note closes.
Item {
    id: note

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    required property string annotationId
    property int tick: 0                // changes whenever the page moves
    property point moved: Qt.point(0, 0) // where the reader dragged it to, from its own place
    property var info: ({})
    signal closeRequested()
    signal menuRequested(Item from)

    readonly property rect mark: { tick; return view.frameOf(annotationId) }
    readonly property rect page: { tick; return info.page !== undefined ? view.pageFrame(info.page) : Qt.rect(0, 0, 0, 0) }
    readonly property bool shown: mark.height > 0 && mark.y < height && mark.y + mark.height > 0
    readonly property color tint: info.color !== undefined ? info.color : Theme.line

    function read() { info = annotations.info(annotationId) }
    function focusText() { area.forceActiveFocus(); area.cursorPosition = area.length }
    function keep() {
        pause.stop()
        if (info.editable && area.text !== info.contents) annotations.setContents(annotationId, area.text)
    }
    function close() { keep(); closeRequested() }

    visible: shown && info.id !== undefined
    Component.onCompleted: { read(); area.text = info.contents || "" }
    Component.onDestruction: keep()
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
        width: 248
        height: header.height + Math.max(72, Math.min(area.implicitHeight, 200)) + 2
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
                    implicitWidth: 24; implicitHeight: 24; iconSize: 14; cornerRadius: 2
                    iconName: "more_horizontal"
                    text: I18n.t("action.more")
                    onClicked: { note.keep(); note.menuRequested(moreButton) }
                }
                AtlasIconButton {
                    implicitWidth: 24; implicitHeight: 24; iconSize: 12; cornerRadius: 2
                    iconName: "dismiss"
                    text: I18n.t("action.close")
                    onClicked: { note.close(); note.view.forceActiveFocus() }
                }
            }
            DragHandler {
                target: null
                property point from
                onActiveChanged: if (active) from = Qt.point(card.x - card.homeX, card.y - card.homeY)
                onTranslationChanged: if (active) note.moved = Qt.point(from.x + translation.x, from.y + translation.y)
            }
            HoverHandler { cursorShape: Qt.SizeAllCursor }
        }
        ScrollView {
            id: scroll
            anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; margins: 2 }
            clip: true
            TextArea {
                id: area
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
                font.family: I18n.contentFamily(text) || I18n.uiFamily
                font.pixelSize: Theme.fontBody
                background: null
                Accessible.name: I18n.t("comment.noteText")
                onTextChanged: if (activeFocus) pause.restart()
                onActiveFocusChanged: if (!activeFocus) note.keep()
                Keys.onEscapePressed: { note.close(); note.view.forceActiveFocus() }
            }
        }
        Timer { id: pause; interval: 2000; onTriggered: note.keep() }
    }
}
