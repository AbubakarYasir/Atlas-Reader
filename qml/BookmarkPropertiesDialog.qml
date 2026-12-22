import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A bookmark's name, look and target, and the reader's own notes and tags for it. With several
// chosen only the look, the one thing they can share.
DialogWindow {
    id: dialog
    title: I18n.t("bookmarks.propertiesTitle")
    required property var bookmarks
    required property var view          // ReaderViewport
    property string nodeId: ""
    property bool several: false
    property int count: 1
    property var look: ({})     // as it was: {bold, italic, color, oneColor}
    property var target: ({})   // as it was: BookmarkModel.actionOf()
    property bool bold: false
    property bool italic: false
    property color ownColor: "transparent"
    property bool colorPicked: false
    property string goes: ""    // "page", "address", "nothing" or "own"
    property string magnify: "" // "", "page", "width", "actual" or "own"

    readonly property string targetKind: target.kind === "place" ? "page" : target.kind === "uri" ? "address" : target.kind === undefined ? "nothing" : "own"
    readonly property string targetZoom: targetKind !== "page" ? "" : target.fit === "page" || target.fit === "width" ? target.fit
                                         : target.fit || target.zoom > 0 && target.zoom !== 1 ? "own" : target.zoom === 1 ? "actual" : ""

    // What the fields say, for setDestination(); null when it is what it was.
    function wanted() {
        if (goes === "own") return null
        if (goes === "nothing") return targetKind === "nothing" ? null : { nothing: true }
        if (goes === "address") return targetKind === "address" && address.text === target.target ? null : { uri: address.text }
        const number = view.pageOfLabel(page.text)
        const samePage = targetKind === "page" && number === target.page + 1
        if (samePage && magnify === targetZoom) return null
        const place = { page: number - 1, fx: samePage ? target.fx : 0, fy: samePage ? target.fy : 0 }
        if (magnify === "page" || magnify === "width") place.fit = magnify
        if (magnify === "actual") place.setZoom = 1
        if (magnify === "own" && target.zoom > 0) place.setZoom = target.zoom
        return place
    }

    function ask(row) {
        const about = bookmarks.get(row)
        nodeId = about.nodeId
        count = about.chosen ? bookmarks.chosenCount : 1
        several = count > 1
        look = bookmarks.lookOf(row)
        bold = look.bold
        italic = look.italic
        ownColor = look.color.length > 0 ? look.color : "transparent"
        colorPicked = false
        target = bookmarks.actionOf(row)
        goes = targetKind
        magnify = targetZoom
        page.text = targetKind === "page" ? AppState.pageLabel(view, target.page + 1) : AppState.pageLabel(view, view.currentPage)
        address.text = targetKind === "address" ? target.target : ""
        problem.text = ""
        name.text = about.title
        notes.text = about.notes
        tags.text = about.tags.join(I18n.rtl ? "، " : ", ")
        open()
        if (several) { boldButton.forceActiveFocus(Qt.TabFocusReason); return }
        name.selectAll()
        name.forceActiveFocus(Qt.TabFocusReason)
    }
    function applyLook() {
        const change = {}
        if (bold !== look.bold) change.bold = bold
        if (italic !== look.italic) change.italic = italic
        if (colorPicked) change.color = ownColor
        if (Object.keys(change).length > 0) bookmarks.setLook(bookmarks.rowOf(nodeId), change)
    }
    function apply() {
        if (several) { applyLook(); close(); return }
        if (goes === "page" && view.pageOfLabel(page.text) < 1) {
            problem.text = I18n.t("nav.noSuchPage", page.text.trim())
            page.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        const place = wanted()
        if (place && goes === "address" && !bookmarks.isAddress(place.uri)) {
            problem.text = I18n.t("bookmarks.refused.badTarget")
            address.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        const list = tags.text.split(/[,،]/).map(tag => tag.trim()).filter((tag, i, all) => tag.length > 0 && all.indexOf(tag) === i)
        const before = bookmarks.get(bookmarks.rowOf(nodeId))
        if (name.text.trim().length > 0 && name.text !== before.title) bookmarks.rename(bookmarks.rowOf(nodeId), name.text)
        applyLook()
        if (place) bookmarks.setDestination(bookmarks.rowOf(nodeId), place)
        if (notes.text !== before.notes || list.join("\n") !== before.tags.join("\n")) bookmarks.setNotes(bookmarks.rowOf(nodeId), notes.text, list)
        close()
    }

    bodyWidth: 432

    component FieldName: Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.xs
        horizontalAlignment: Text.AlignLeft
        color: Theme.ink
        font.family: I18n.uiFamily
        font.pixelSize: Theme.fontBody
    }

    body: ColumnLayout {
        spacing: Theme.xs
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        FieldName { visible: dialog.several; Layout.topMargin: 0; text: I18n.t("bookmarks.several", dialog.count) }
        FieldName { visible: !dialog.several; text: I18n.t("bookmarks.renameField") }
        AtlasTextField {
            id: name
            visible: !dialog.several
            Layout.fillWidth: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("bookmarks.renameField")
            onAccepted: dialog.apply()
        }
        FieldName { text: I18n.t("bookmarks.look") }
        RowLayout {
            spacing: Theme.md
            Row {
                spacing: 2
                OptionButton { id: boldButton; single: false; iconName: "text_bold"; text: I18n.t("comment.text.bold"); on: dialog.bold; onClicked: dialog.bold = !on }
                OptionButton { single: false; iconName: "text_italic"; text: I18n.t("comment.text.italic"); on: dialog.italic; onClicked: dialog.italic = !on }
            }
            ColorSwatches {
                allowNone: true
                noneText: I18n.t("bookmarks.noColor")
                current: dialog.ownColor
                mixed: dialog.look.oneColor === false && !dialog.colorPicked
                onPicked: (value) => { dialog.ownColor = value; dialog.colorPicked = true }
            }
        }
        FieldName { visible: !dialog.several; text: I18n.t("bookmarks.goesTo") }
        AtlasComboBox {
            id: goesBox
            visible: !dialog.several
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.controlHeight
            font.pixelSize: Theme.fontBody
            name: I18n.t("bookmarks.goesTo")
            model: [{ value: "page", label: I18n.t("bookmarks.goesTo.page") }, { value: "address", label: I18n.t("bookmarks.goesTo.address") },
                    { value: "nothing", label: I18n.t("bookmarks.goesTo.nothing") }].concat(dialog.targetKind === "own" ? [{ value: "own", label: I18n.t("bookmarks.goesTo.own") }] : [])
            value: dialog.goes
            onChosen: (value) => { dialog.goes = value; problem.text = "" }
        }
        RowLayout {
            visible: !dialog.several && dialog.goes === "page"
            spacing: Theme.sm
            AtlasTextField {
                id: page
                Layout.preferredWidth: 88
                Accessible.name: I18n.t("nav.goToPage")
                onAccepted: dialog.apply()
            }
            Label { text: "/ " + dialog.view.pageCount; color: Theme.muted; font.family: I18n.uiFamily; font.pixelSize: Theme.fontCaption }
            AtlasComboBox {
                id: zoomBox
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.controlHeight
                font.pixelSize: Theme.fontBody
                name: I18n.t("zoom.level")
                model: [{ value: "", label: I18n.t("bookmarks.inheritZoom") }, { value: "page", label: I18n.t("zoom.fitPage") }, { value: "width", label: I18n.t("zoom.fitWidth") },
                        { value: "actual", label: I18n.t("zoom.actualSize") }]
                       .concat(dialog.targetZoom === "own" ? [{ value: "own", label: dialog.target.zoom > 0 ? Math.round(dialog.target.zoom * 100) + "%" : I18n.t("bookmarks.goesTo.own") }] : [])
                value: dialog.magnify
                onChosen: (value) => dialog.magnify = value
            }
        }
        AtlasTextField {
            id: address
            visible: !dialog.several && dialog.goes === "address"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            LayoutMirroring.enabled: false   // addresses run from left to right in every language
            Accessible.name: I18n.t("bookmarks.goesTo.address")
            onAccepted: dialog.apply()
        }
        Label {
            id: problem
            visible: text.length > 0
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.Wrap
            color: Theme.danger
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontCaption
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        FieldName { visible: !dialog.several; text: I18n.t("bookmarks.notes") }
        Rectangle {
            visible: !dialog.several
            Layout.fillWidth: true
            Layout.preferredHeight: 120
            radius: Theme.radiusSmall
            color: Theme.raised
            border.width: notes.activeFocus ? Theme.fieldFocusLine : 1
            border.color: notes.activeFocus ? Theme.focusRing : Theme.controlBorder
            AtlasScrollView {
                anchors.fill: parent
                anchors.margins: 2
                TextArea {
                    id: notes
                    ContextMenu.menu: AtlasTextMenu { editor: notes }
                    leftPadding: Theme.md - 2
                    rightPadding: Theme.scrollBar
                    topPadding: Theme.xs
                    bottomPadding: Theme.xs
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    KeyNavigation.priority: KeyNavigation.BeforeItem // Tab goes on to the next field
                    KeyNavigation.tab: tags
                    KeyNavigation.backtab: dialog.goes === "address" ? address : dialog.goes === "page" ? zoomBox : goesBox
                    color: Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    font.family: I18n.contentFamily(text) || I18n.uiFamily
                    font.pixelSize: Theme.fontBody
                    background: null
                    Accessible.name: I18n.t("bookmarks.notes")
                }
            }
        }
        FieldName { visible: !dialog.several; text: I18n.t("bookmarks.tags") }
        AtlasTextField {
            id: tags
            visible: !dialog.several
            Layout.fillWidth: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("bookmarks.tags")
            Accessible.description: I18n.t("bookmarks.tagsHint")
            onAccepted: dialog.apply()
        }
        Label {
            visible: !dialog.several
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.Wrap
            text: I18n.t("bookmarks.tagsHint")
            color: Theme.muted
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontCaption
        }
        RowLayout {
            Layout.topMargin: Theme.md
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { kind: "primary"; Layout.minimumWidth: 88; text: I18n.t("prefs.ok"); onClicked: dialog.apply() }
            AtlasButton { Layout.minimumWidth: 88; text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
