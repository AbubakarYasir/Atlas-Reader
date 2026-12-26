import QtQuick

// Asked when a book's file now holds what looks like another book. Nothing is changed
// until the reader answers; closing it leaves the book read-only.
MessageWindow {
    id: dialog
    title: I18n.t("different.title")
    property string fileName: ""
    signal answered(string answer) // "same" or "another"

    warning: true
    text: I18n.t("different.text", fileName)
    detail: I18n.t("different.another.hint") + "\n" + I18n.t("different.same.hint")
    onOpened: another.forceActiveFocus(Qt.TabFocusReason)

    AtlasButton {
        id: another
        kind: "primary"
        text: I18n.t("different.another")
        onClicked: { dialog.close(); dialog.answered("another") }
    }
    AtlasButton {
        text: I18n.t("different.same")
        onClicked: { dialog.close(); dialog.answered("same") }
    }
}
