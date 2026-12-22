import QtQuick

// Asked before a folder or a book leaves the Library: what goes, and that no file does.
MessageWindow {
    id: dialog
    property var folder: null // one of libraryController.roots
    property var book: null   // or { documentId, name }

    title: I18n.t(book ? "library.removeBook.title" : "library.removeFolder.title")
    text: I18n.t(book ? "library.removeBook.text" : "library.removeFolder.text", I18n.isolate(book ? book.name : folder ? folder.name : ""))
    detail: I18n.t(book ? "library.removeBook.hint" : "library.removeFolder.hint")
    onOpened: remove.forceActiveFocus(Qt.TabFocusReason)

    AtlasButton {
        id: remove
        kind: "primary"
        text: I18n.t("library.removeFolder.remove")
        onClicked: {
            dialog.close()
            if (dialog.book) libraryController.removeBook(dialog.book.documentId)
            else libraryController.removeRoot(dialog.folder.id)
        }
    }
    AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
}
