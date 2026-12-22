import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Asked before a folder leaves the library: what goes, and that no file does.
DialogWindow {
    id: dialog
    title: I18n.t("library.removeFolder.title")
    property var folder: null // one of libraryController.roots

    bodyWidth: 412
    closePolicy: Popup.CloseOnEscape
    onOpened: remove.forceActiveFocus(Qt.TabFocusReason)

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
            color: Theme.ink
            text: I18n.t("library.removeFolder.text", I18n.isolate(dialog.folder ? dialog.folder.name : ""))
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
            color: Theme.muted
            text: I18n.t("library.removeFolder.hint")
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton {
                text: I18n.t("prefs.cancel")
                onClicked: dialog.close()
            }
            AtlasButton {
                id: remove
                highlighted: true
                text: I18n.t("library.removeFolder.remove")
                onClicked: { dialog.close(); libraryController.removeRoot(dialog.folder.id) }
            }
        }
    }
}
