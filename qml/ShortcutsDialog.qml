import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Help > Keyboard Shortcuts. The commands come from the same table as the command
// search, so a command with keys is always listed: one that no group names is under Other.
DialogWindow {
    id: dialog
    title: I18n.t("shortcuts.title")
    bodyWidth: 520
    property var commands: []

    // Keys that are no command of their own.
    readonly property var others: [
        { id: "nextScreen", key: "shortcuts.nextScreen", keys: "Page Down, Space" },
        { id: "previousScreen", key: "shortcuts.previousScreen", keys: "Page Up, Shift+Space" },
        { id: "tabRight", key: "shortcuts.tabRight", keys: "Ctrl+Shift+Page Down" },
        { id: "tabLeft", key: "shortcuts.tabLeft", keys: "Ctrl+Shift+Page Up" },
        { id: "deleteChosen", key: "shortcuts.deleteChosen", keys: "Delete" },
        { id: "goToRibbon", key: "shortcuts.ribbon", keys: "F10" },
        { id: "goToThePage", key: "shortcuts.page", keys: "F5" },
        { id: "goToPanel", key: "shortcuts.panel", keys: "Ctrl+Shift+F5" },
        { id: "nextTab", key: "shortcuts.nextTab", keys: "Ctrl+Tab" },
        { id: "previousTab", key: "shortcuts.previousTab", keys: "Ctrl+Shift+Tab" },
        { id: "nextResult", key: "shortcuts.nextResult", keys: "F3" },
        { id: "previousResult", key: "shortcuts.previousResult", keys: "Shift+F3" },
        { id: "deselect", key: "action.deselectAll", keys: "Ctrl+Shift+A" },
        { id: "pasteInPlace", key: "comment.pasteInPlace", keys: "Ctrl+Shift+V" },
        { id: "nextMark", key: "shortcuts.nextMark", keys: "Shift+U" },
        { id: "nextDrawing", key: "shortcuts.nextDrawing", keys: "Shift+D" },
        { id: "nextColor", key: "shortcuts.nextColor", keys: "Shift+L" },
        { id: "pickColor", key: "shortcuts.pickColor", keys: "Shift+1 – 0" },
        { id: "editNote", key: "comment.openNote", keys: "Shift+O" },
        { id: "shortcutList", key: "shortcuts.title", keys: "F1" },
        { id: "rightPanel", key: "shortcuts.rightPanel", keys: "Shift+F4" },
        { id: "nextPart", key: "shortcuts.nextPart", keys: "F6" },
        { id: "previousPart", key: "shortcuts.previousPart", keys: "Shift+F6" },
        { id: "commandSearch", key: "commandCenter.open", keys: "Alt+Q" },
        { id: "menu", key: "shortcuts.menu", keys: "Shift+F10" },
        { id: "leave", key: "shortcuts.leave", keys: "Esc" }
    ]
    readonly property var letters: [
        { id: "lastMark", key: "shortcuts.lastMark", keys: "U" },
        { id: "lastDrawing", key: "shortcuts.lastDrawing", keys: "D" }
    ]
    readonly property var groups: [
        { key: "ribbon.file", ids: ["open", "addFolder", "rescan", "save", "saveAs", "closeTab", "reopenTab", "closeAll", "nextTab", "previousTab", "tabRight", "tabLeft", "preferences", "exit"] },
        { key: "shortcuts.pages", ids: ["goToPage", "nextScreen", "previousScreen", "firstPage", "previousPage", "nextPage", "lastPage", "previousView", "nextView", "autoScroll"] },
        { key: "ribbon.view", ids: ["zoomIn", "zoomOut", "zoomTo", "actualSize", "fitPage", "fitWidth", "fitVisible", "rotateClockwise", "rotateCounterclockwise", "readMode", "fullScreen", "togglePanels", "rightPanel", "ribbon"] },
        { key: "ribbon.edit", ids: ["undo", "redo", "copy", "cut", "paste", "pasteInPlace", "selectAll", "deselect", "deleteChosen", "find", "search", "nextResult", "previousResult", "bookmark"] },
        { key: "shortcuts.tools", ids: ["hand", "selectText", "marqueeZoom", "snapshot", "textCursor"] },
        { key: "ribbon.comment", ids: [] }, // the comment tools, and what is said below
        { key: "ribbon.accessibility", ids: ["shortcutList", "commandSearch", "goToRibbon", "goToThePage", "goToPanel", "nextPart", "previousPart", "menu", "leave"] }
    ]
    readonly property var commentIds: ["nextComment", "previousComment", "showComments", "hideComments", "exportComments", "exportHighlights", "nextMark", "lastMark", "nextDrawing", "lastDrawing", "nextColor", "pickColor", "editNote"]

    readonly property var rows: {
        const words = I18n.fold(field.text.trim())
        const all = commands.filter(c => c.keys && c.keys.length > 0).concat(others, preferences.singleKeys ? letters : [])
        const left = {}
        for (const c of all) left[c.id] = c
        const out = []
        const add = (key, items) => {
            const title = I18n.t(key)
            const wanted = items.filter(c => words.length === 0 || I18n.fold([title, I18n.t(c.key), I18n.english(c.key), keysOf(c)].join(" ")).indexOf(words) >= 0)
            for (let i = 0; i < wanted.length; ++i)
                out.push({ heading: i === 0 ? title : "", name: I18n.t(wanted[i].key), keys: keysOf(wanted[i]) })
        }
        const take = (id) => { const c = left[id]; delete left[id]; return c }
        for (const g of groups) {
            const ids = g.key !== "ribbon.comment" ? g.ids
                : all.filter(c => c.id.indexOf("comment:") === 0).map(c => c.id).concat(commentIds)
            add(g.key, ids.map(take).filter(c => c !== undefined))
        }
        add("shortcuts.other", all.filter(c => left[c.id] !== undefined))
        return out
    }
    // The single letters are shown to those who turned them on.
    function keysOf(command) {
        const letter = !preferences.singleKeys ? "" : command.id === "hand" ? "H" : command.id === "selectText" ? "V" : command.letter || ""
        return letter.length > 0 ? command.keys + ", " + letter : command.keys
    }
    onOpened: { field.clear(); field.forceActiveFocus() }

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        AtlasSearchField {
            id: field
            Layout.fillWidth: true
            placeholderText: I18n.t("shortcuts.find")
            Accessible.name: placeholderText
            Keys.onDownPressed: { list.forceActiveFocus(Qt.TabFocusReason); if (list.currentIndex < 0) list.currentIndex = 0 }
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(440, dialog.maximumContentHeight - 120)
            clip: true
            model: dialog.rows
            currentIndex: -1
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: dialog.title
            onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
            onCurrentIndexChanged: if (activeFocus && currentItem) Accessible.announce(currentItem.spoken)
            delegate: Column {
                id: row
                required property int index
                required property var modelData
                readonly property string spoken: modelData.name + ", " + modelData.keys
                width: ListView.view.width
                Accessible.role: Accessible.ListItem
                Accessible.name: spoken
                Label {
                    visible: row.modelData.heading.length > 0
                    width: parent.width
                    topPadding: row.index === 0 ? 0 : Theme.md
                    bottomPadding: Theme.xs
                    horizontalAlignment: Text.AlignLeft
                    text: row.modelData.heading
                    color: Theme.muted
                    Accessible.role: Accessible.Heading
                }
                Rectangle {
                    width: parent.width
                    height: Math.max(Theme.menuRowMinimum, line.implicitHeight + 4)
                    color: "transparent"
                    border.width: list.activeFocus && row.ListView.isCurrentItem ? 1 : 0
                    border.color: Theme.focusRing
                    RowLayout {
                        id: line
                        anchors.fill: parent
                        anchors.leftMargin: Theme.sm
                        anchors.rightMargin: Theme.lg
                        spacing: Theme.md
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            elide: Text.ElideRight
                            text: row.modelData.name
                            color: Theme.ink
                        }
                        Label { text: I18n.ltr(row.modelData.keys); color: Theme.muted }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: dialog.rows.length === 0
            text: I18n.t("commandCenter.none")
            color: Theme.muted
        }
        AtlasButton { Layout.alignment: Qt.AlignRight; kind: "primary"; text: I18n.t("action.close"); onClicked: dialog.close() }
    }
}
