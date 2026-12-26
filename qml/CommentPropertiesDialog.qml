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
    property string reply: ""           // the ID of a reply, which is never chosen on the page
    property var history: []            // what reviewers said of it, the oldest first

    function ask(id) {
        reply = id || ""
        info = reply.length > 0 ? Object.assign({ count: 1 }, annotations.info(reply)) : annotations.selectionInfo
        if (!info.count) return
        about = several ? {} : annotations.info(reply || annotations.selection[0])
        history = []
        if (!several) annotations.askReviewHistory(about.id)
        author.text = info.author || ""
        subject.text = info.subject || ""
        locked.checked = info.locked === true
        open()
        if (author.enabled) { author.selectAll(); author.forceActiveFocus(Qt.TabFocusReason) }
        else locked.forceActiveFocus(Qt.TabFocusReason)
    }
    Connections {
        target: dialog.annotations
        function onReviewHistoryReady(id, marks) { if (id === dialog.about.id) dialog.history = marks }
    }
    function apply() {
        const change = {}
        if (author.text.trim() !== (info.author || "")) change.author = author.text
        if (subject.text.trim() !== (info.subject || "")) change.subject = subject.text
        const lock = locked.checked !== (info.locked === true)
        const mark = annotations.stepMark()
        if (lock && !locked.checked) annotations.lockSelected(false)   // a locked one takes no change
        if (Object.keys(change).length > 0) annotations.setDetails(change, reply)
        if (lock && locked.checked) annotations.lockSelected(true)
        annotations.joinSteps(mark)
        close()
    }

    bodyWidth: 400

    component Name: Label {
        Layout.alignment: Qt.AlignVCenter
        horizontalAlignment: Text.AlignLeft
        color: Theme.ink
        font.family: I18n.uiFamily
    }
    component Fact: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        elide: Text.ElideRight
        color: Theme.muted
        font.family: I18n.uiFamily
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
        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.history.length > 0
            spacing: Theme.xs
            Name { text: I18n.t("comment.history") }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.min(historyList.contentHeight, 132) + 2
                color: "transparent"
                border.width: historyList.activeFocus ? Theme.fieldFocusLine : 1
                border.color: historyList.activeFocus ? Theme.focusRing : Theme.controlBorder
                radius: Theme.radiusSmall
                ListView {
                    id: historyList
                    anchors { fill: parent; margins: 1 }
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    model: dialog.history
                    ScrollBar.vertical: AtlasScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: I18n.t("comment.history")
                    delegate: Item {
                        id: mark
                        required property var modelData
                        readonly property string what: modelData.tick ? I18n.t("comments.checked." + (modelData.state === "marked" ? "yes" : "no"))
                            : CommentTools.statuses.indexOf(modelData.state) >= 0 ? I18n.t("comment.status." + modelData.state) : I18n.content(modelData.state)
                        readonly property string when: CommentTools.dateText(modelData.at)
                        width: ListView.view.width
                        height: line.implicitHeight + Theme.xs * 2
                        Accessible.role: Accessible.ListItem
                        Accessible.name: [what, modelData.by, when].filter(s => s).join(", ")
                        RowLayout {
                            id: line
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.sm; rightMargin: Theme.md }
                            spacing: Theme.sm
                            Label { Layout.preferredWidth: 100; text: mark.what; color: Theme.ink; elide: Text.ElideRight; horizontalAlignment: Text.AlignLeft }
                            Label { Layout.fillWidth: true; text: I18n.content(mark.modelData.by); color: Theme.ink; elide: Text.ElideRight; horizontalAlignment: Text.AlignLeft; font.family: I18n.contentFamily(text) || I18n.uiFamily }
                            Label { text: mark.when; color: Theme.muted }
                        }
                    }
                }
            }
        }
        AtlasCheckBox { id: locked; visible: dialog.reply.length === 0; enabled: dialog.info.lockable === true; text: I18n.t("comment.locked") }
        RowLayout {
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { kind: "primary"; text: I18n.t("prefs.ok"); onClicked: dialog.apply() }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
