import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A bookmark's name, and the reader's own notes and tags for it. Find a bookmark looks in all three.
DialogWindow {
    id: dialog
    title: I18n.t("bookmarks.propertiesTitle")
    required property var bookmarks
    property string nodeId: ""

    function ask(row) {
        const about = bookmarks.get(row)
        nodeId = about.nodeId
        name.text = about.title
        notes.text = about.notes
        tags.text = about.tags.join(I18n.rtl ? "، " : ", ")
        open()
        name.selectAll()
        name.forceActiveFocus(Qt.TabFocusReason)
    }
    function apply() {
        const list = tags.text.split(/[,،]/).map(tag => tag.trim()).filter((tag, i, all) => tag.length > 0 && all.indexOf(tag) === i)
        const before = bookmarks.get(bookmarks.rowOf(nodeId))
        if (name.text.trim().length > 0 && name.text !== before.title) bookmarks.rename(bookmarks.rowOf(nodeId), name.text)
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
        FieldName { text: I18n.t("bookmarks.renameField") }
        AtlasTextField {
            id: name
            Layout.fillWidth: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("bookmarks.renameField")
            onAccepted: dialog.apply()
        }
        FieldName { text: I18n.t("bookmarks.notes") }
        Rectangle {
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
                    KeyNavigation.backtab: name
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
        FieldName { text: I18n.t("bookmarks.tags") }
        AtlasTextField {
            id: tags
            Layout.fillWidth: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("bookmarks.tags")
            Accessible.description: I18n.t("bookmarks.tagsHint")
            onAccepted: dialog.apply()
        }
        Label {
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
