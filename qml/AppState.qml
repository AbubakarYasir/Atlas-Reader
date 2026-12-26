pragma Singleton
import QtQuick

// Window-level UI state shared by views (not persisted).
QtObject {
    property bool readMode: false
    // The Search panel of every tab looks in the same place and shows the same results.
    property string searchScope: "book"
    property string searchFolder: ""
    property var bookHit: null      // a result in another book, for the tab that shows it
    property bool lockSideways: false // scroll lock, while its buttons are in the status bar
    property bool lockUpDown: false
    property bool fullScreen: false
    property int savesRunning: 0
    // What F4 and Shift+F4 bring back.
    property string lastPanel: "bookmarks"
    property string lastRightPanel: "search"
    readonly property bool chromeHidden: readMode || fullScreen
    // The number printed on a page where the PDF has its own numbering, as in the page box.
    function pageLabel(view, page) {
        const labels = view ? view.pageLabels : []
        return page >= 1 && page <= labels.length ? labels[page - 1] : String(page)
    }
    // The place of a bookmark, with the zoom it sets: "" (as the reader has it), "actual", "page", "width", "height" or "visible".
    function withZoom(place, zoom) {
        return Object.assign({}, place, zoom === "actual" ? { setZoom: 1 } : zoom.length > 0 ? { fit: zoom } : {})
    }
    // Buttons of which one is on (`inGroup`), as radio buttons in Windows: Tab comes to the
    // one that is on, the arrows go to the others.
    function group(item) { return Array.from(item.parent.children).filter(c => c.inGroup === true && c.visible && c.enabled) }
    function groupStop(item) {
        const all = item.parent ? group(item) : []
        return item.on || all[0] === item && !all.some(c => c.on)
    }
    function groupKey(item, event, mirrored) {
        const by = event.key === Qt.Key_Down || event.key === (mirrored ? Qt.Key_Left : Qt.Key_Right) ? 1
                 : event.key === Qt.Key_Up || event.key === (mirrored ? Qt.Key_Right : Qt.Key_Left) ? -1 : 0
        if (by === 0 || item.inGroup !== true || event.modifiers & ~Qt.KeypadModifier) return
        const all = group(item)
        all[(all.indexOf(item) + by + all.length) % all.length].forceActiveFocus(Qt.TabFocusReason)
        event.accepted = true
    }
    // The two Windows keys for a right-click menu. Laptops often have only the second.
    function isMenuKey(event) {
        return event.key === Qt.Key_Menu || event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)
    }
    // Home, End, Page Up and Page Down in a list or a grid, which move only by arrow keys on their own.
    function listKey(view, event) {
        const columns = view.cellWidth > 0 ? Math.max(1, Math.floor(view.width / view.cellWidth + 0.01)) : 1
        const row = view.cellHeight || (view.currentItem ? view.currentItem.height + view.spacing : view.height)
        const screen = columns * Math.max(1, Math.floor(view.height / row))
        const to = { [Qt.Key_Home]: 0, [Qt.Key_End]: view.count - 1, [Qt.Key_PageUp]: view.currentIndex - screen, [Qt.Key_PageDown]: view.currentIndex + screen }[event.key]
        if (to === undefined || event.modifiers !== Qt.NoModifier || view.count === 0) return false
        view.currentIndex = Math.max(0, Math.min(view.count - 1, to))
        event.accepted = true
        return true
    }
    // Foxit's zoom list, for the ribbon and the status bar.
    readonly property var zoomLevels: readerController.zoomLevels()
}
