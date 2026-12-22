import QtQuick

// Asked before a folder leaves the library: what goes, and that no file does.
MessageWindow {
    id: dialog
    title: I18n.t("library.removeFolder.title")
    property var folder: null // one of libraryController.roots

    text: I18n.t("library.removeFolder.text", I18n.isolate(folder ? folder.name : ""))
    detail: I18n.t("library.removeFolder.hint")
    onOpened: remove.forceActiveFocus(Qt.TabFocusReason)

    AtlasButton {
        id: remove
        kind: "primary"
        text: I18n.t("library.removeFolder.remove")
        onClicked: { dialog.close(); libraryController.removeRoot(dialog.folder.id) }
    }
    AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
}
