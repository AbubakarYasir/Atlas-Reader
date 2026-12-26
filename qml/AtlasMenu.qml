import QtQuick
import QtQuick.Controls.Basic

// Every Atlas menu, right-click or drop-down. As in Foxit: icons and check marks in
// one column, separators that start at the words, keys at the far edge, a thin border
// and a soft shadow. Never taller than the window (it scrolls instead).
Menu {
    id: menu
    property bool applies: true // false leaves the row of a submenu out
    property string iconName: ""
    signal ran() // one of its rows was chosen
    // The rows are drawn when the menu opens for the first time (AtlasMenuItem). Whoever
    // needs its size before that calls draw().
    property bool drawn: false
    property bool measured: false // every row is there: its size changes once, not row by row
    function draw() {
        if (drawn) return
        drawn = true
        measured = true
    }
    // Room for icons and check marks, only when a row has one.
    readonly property bool hasGutter: drawn && rows().some(row => row.choice === true || (row.iconName || "").length > 0)

    // In a menu that scrolls, the bar has a place of its own beside the keys.
    readonly property int barRoom: measured && list.implicitHeight > list.height + 1 ? Theme.scrollBar : 0

    function rows() {
        const found = []
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.applies !== false && item.separatorOf === undefined) found.push(item)
        }
        return found
    }
    // A separator shows only between two groups that both have rows.
    function separates(line) {
        if (!drawn) return false
        let before = false
        let reached = false
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (!item) continue
            if (item === line) { reached = true; continue }
            if (item.separatorOf !== undefined) { if (reached) return false; continue }
            if (item.applies === false) continue
            if (reached) return before
            before = true
        }
        return false
    }
    onCountChanged: {
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.separatorOf !== undefined) item.separatorOf = menu
        }
    }

    // As in every Windows menu, the arrow keys go round and Home and End reach the ends.
    function step(from, by) {
        for (let n = 0, i = from; n < count; ++n) {
            i = (i + by + count) % count
            const item = itemAt(i)
            if (item && item.applies !== false && item.separatorOf === undefined && item.enabled) { currentIndex = i; return }
        }
    }

    // A letter goes to the next row that begins with it.
    function stepTo(letter) {
        const wanted = I18n.fold(letter)
        if (wanted.trim().length === 0) return false
        for (let n = 1; n <= count; ++n) {
            const at = (Math.max(currentIndex, -1) + n) % count
            const item = itemAt(at)
            if (!item || item.applies === false || item.separatorOf !== undefined || !item.enabled) continue
            if (I18n.fold(item.text).indexOf(wanted) === 0) { currentIndex = at; return true }
        }
        return false
    }

    onAboutToShow: {
        draw()
        list.ToolTip.toolTip.close() // it would lie over the rows
    }
    margins: Theme.sm
    padding: Theme.xs
    overlap: Theme.xs
    height: Math.min(implicitHeight, Math.max(Theme.menuRowMinimum,
        (list.Window.window ? list.Window.window.height : implicitHeight) - 2 * margins))
    width: {
        let widest = 0
        if (measured) for (const row of rows()) widest = Math.max(widest, row.implicitWidth)
        return Math.min(Math.max(Theme.menuMinimumWidth, widest + leftPadding + rightPadding), Theme.menuMaximumWidth)
    }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast; easing.type: Easing.OutCubic } }
    // No fade at the end: Qt gives the keyboard back when a menu is gone, and by then a note
    // or a name opened by the chosen row already has it.
    delegate: AtlasMenuItem {} // rows that open a submenu
    background: Loader { active: menu.drawn; sourceComponent: TipSurface {} }
    contentItem: ListView {
        id: list
        // The rows themselves are added up: contentHeight is a guess that changes with the height.
        implicitHeight: {
            let sum = 0
            if (menu.measured) for (let i = 0; i < menu.count; ++i) {
                const item = menu.itemAt(i)
                if (item) sum += item.height
            }
            return sum
        }
        model: menu.contentModel
        currentIndex: menu.currentIndex
        clip: true
        Keys.onDownPressed: menu.step(menu.currentIndex, 1)
        Keys.onUpPressed: menu.step(menu.currentIndex < 0 ? 0 : menu.currentIndex, -1)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home) menu.step(-1, 1)
            else if (event.key === Qt.Key_End) menu.step(0, -1)
            else if (event.key === Qt.Key_F10) menu.dismiss()
            else if (!menu.stepTo(event.text)) return
            event.accepted = true
        }
        interactive: contentHeight > height
        ScrollBar.vertical: AtlasScrollBar {}
    }
}
