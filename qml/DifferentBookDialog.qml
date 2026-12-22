import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Asked when a book's file now holds what looks like another book. Nothing is changed
// until the reader answers; closing it leaves the book read-only.
DialogWindow {
    id: dialog
    title: I18n.t("different.title")
    property string fileName: ""
    signal answered(string answer) // "same" or "another"

    bodyWidth: 412
    closePolicy: Popup.CloseOnEscape
    onOpened: another.forceActiveFocus(Qt.TabFocusReason)

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
            color: Theme.ink
            text: I18n.t("different.text", dialog.fileName)
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
            color: Theme.muted
            text: I18n.t("different.another.hint") + "\n" + I18n.t("different.same.hint")
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton {
                text: I18n.t("different.same")
                onClicked: { dialog.close(); dialog.answered("same") }
            }
            AtlasButton {
                id: another
                highlighted: true
                text: I18n.t("different.another")
                onClicked: { dialog.close(); dialog.answered("another") }
            }
        }
    }
}
