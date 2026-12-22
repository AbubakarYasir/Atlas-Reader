import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// What a comment is, who wrote it, what it is about and whether it is locked. For several
// chosen comments a field that differs starts empty, and only what is changed is written.
DialogWindow {
    id: dialog
    title: I18n.t("comment.propertiesTitle")
    required property var annotations   // AnnotationDocument
    property var view: null             // ReaderViewport
    property var info: ({})             // as it was: AnnotationDocument.selectionInfo
    property var about: ({})            // and AnnotationDocument.info() of the only one
    readonly property bool several: info.count > 1

    function ask() {
        info = annotations.selectionInfo
        if (!info.count) return
        about = several ? {} : annotations.info(annotations.selection[0])
        author.text = info.author || ""
        subject.text = info.subject || ""
        locked.checked = info.locked === true
        open()
        if (author.enabled) { author.selectAll(); author.forceActiveFocus(Qt.TabFocusReason) }
        else locked.forceActiveFocus(Qt.TabFocusReason)
    }
    function apply() {
        const change = {}
        if (author.text.trim() !== (info.author || "")) change.author = author.text
        if (subject.text.trim() !== (info.subject || "")) change.subject = subject.text
        const lock = locked.checked !== (info.locked === true)
        if (lock && !locked.checked) annotations.lockSelected(false)   // a locked one takes no change
        if (Object.keys(change).length > 0) annotations.setDetails(change)
        if (lock && locked.checked) annotations.lockSelected(true)
        close()
    }

    bodyWidth: 400

    component Name: Label {
        Layout.alignment: Qt.AlignVCenter
        horizontalAlignment: Text.AlignLeft
        color: Theme.ink
        font.family: I18n.uiFamily
        font.pixelSize: Theme.fontBody
    }
    component Fact: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        elide: Text.ElideRight
        color: Theme.muted
        font.family: I18n.uiFamily
        font.pixelSize: Theme.fontBody
    }
    component Field: AtlasTextField {
        Layout.fillWidth: true
        enabled: dialog.info.editable === true || dialog.info.locked === true && !locked.checked
        maximumLength: 250
        font.family: I18n.contentFamily(text) || I18n.uiFamily
        onAccepted: dialog.apply()
    }

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.lg
            rowSpacing: Theme.sm
            Name { text: I18n.t("comments.byType") }
            Fact {
                text: (dialog.info.kind ? I18n.t(CommentTools.kind(dialog.info.kind).key) : I18n.t("comment.mixed"))
                      + (dialog.several ? " (" + dialog.info.count + ")" : "")
            }
            Name { visible: dialog.info.page >= 0; text: I18n.t("comment.page") }
            Fact { visible: dialog.info.page >= 0; text: dialog.view && dialog.info.page >= 0 ? AppState.pageLabel(dialog.view, dialog.info.page + 1) : "" }
            Name { text: I18n.t("comments.byAuthor") }
            Field { id: author; Accessible.name: I18n.t("comments.byAuthor") }
            Name { text: I18n.t("comment.subject") }
            Field { id: subject; Accessible.name: I18n.t("comment.subject") }
            Name { visible: created.visible; text: I18n.t("comment.created") }
            Fact { id: created; visible: text.length > 0; text: CommentTools.dateText(dialog.about.created || "") }
            Name { visible: modified.visible; text: I18n.t("comment.modified") }
            Fact { id: modified; visible: text.length > 0; text: CommentTools.dateText(dialog.about.modified || "") }
        }
        AtlasCheckBox { id: locked; enabled: dialog.info.lockable === true; text: I18n.t("comment.locked") }
        RowLayout {
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { kind: "primary"; Layout.minimumWidth: 88; text: I18n.t("prefs.ok"); onClicked: dialog.apply() }
            AtlasButton { Layout.minimumWidth: 88; text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
