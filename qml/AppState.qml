pragma Singleton
import QtQuick

// Window-level UI state shared by views (not persisted).
QtObject {
    property bool readMode: false
    // The Search panel of every tab looks in the same place and shows the same results.
    property string searchScope: "book"
    property string searchFolder: ""
    property var bookHit: null      // a result in another book, for the tab that shows it
    property bool textCursor: false // the arrow keys go through the text (F7)
    property bool fullScreen: false
    readonly property bool chromeHidden: readMode || fullScreen
    // The two Windows keys for a right-click menu. Laptops often have only the second.
    // The number printed on a page where the PDF has its own numbering, as in the page box.
    function pageLabel(view, page) {
        const labels = view ? view.pageLabels : []
        return page >= 1 && page <= labels.length ? labels[page - 1] : String(page)
    }
    function isMenuKey(event) {
        return event.key === Qt.Key_Menu || event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)
    }
    // Foxit's zoom list, for the ribbon and the status bar.
    readonly property var zoomLevels: [0.0833, 0.125, 0.25, 0.3333, 0.5, 0.6667, 0.75, 1, 1.25, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32, 64]
}
