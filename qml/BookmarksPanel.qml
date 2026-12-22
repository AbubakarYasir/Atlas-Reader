import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import Atlas.Reader

// Bookmarks panel (Foxit navigation pane → Bookmarks; N5.3). The book's own
// outline plus the reader's bookmarks, in one tree. Click or Enter goes there;
// everything else is on the keyboard too (DESIGN.md §6):
//   Ctrl+click, Shift+click, Shift+arrows, Ctrl+Space, Ctrl+A choose several ·
//   Ctrl+X cut, Ctrl+V paste after, Ctrl+Shift+V paste under, Esc leaves them where they are ·
//   F2 rename · Delete delete (PDF bookmarks are hidden instead) ·
//   Alt+Shift+Up/Down move · Alt+Shift+Right/Left nest/un-nest (mirrored in RTL) ·
//   Right/Left expand/collapse (mirrored in RTL) · Ctrl+Z / Ctrl+Y undo/redo ·
//   Shift+F10 or the Menu key for the bookmark menu.
// Bookmarks that differ from the PDF carry a small icon with the reason in
// words (tooltip and screen reader); colour is never the only signal.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    required property var bookmarks     // BookmarkModel
    signal toastRequested(string text)
    signal problemReported(string text)
    signal followRequested(var action) // what BookmarkModel.actionOf() gives
    signal autoCreateRequested()
    signal exportRequested(bool chosen) // the chosen ones, or all
    signal importRequested()
    signal recoveryRequested()
    signal differentBookRequested()
    readonly property int currentRow: list.currentIndex

    color: Theme.panel

    readonly property bool mirrored: I18n.rtl
    readonly property bool canEdit: bookmarks.editable
    // Text size follows the user's zoom of the panel (Foxit: A+ / A-, pinch,
    // Ctrl+wheel). Every script at the same size, as in Foxit.
    readonly property int textSize: preferences.bookmarkTextSize
    property real wheelRest: 0
    // Why the bookmarks can't be changed, for the notice here and the tab's messages.
    function readOnlyMessage() {
        const reason = bookmarks.statusReason || "storageError"
        return I18n.t("bookmarks.readOnly." + (reason === "outlineUnsupported" && bookmarks.totalCount === 0 ? "outlineUnreadable" : reason))
    }
    function titleSize(title) { return textSize }
    function zoomText(steps) { preferences.bookmarkTextSize = textSize + steps }
    // Every row the same height whatever its script, so Urdu, Arabic and English
    // rows line up as in Foxit: 26 px at the default 14 px text.
    readonly property int rowHeight: Math.max(Theme.touch ? 40 : 24, Math.round(textSize * 1.85))
    property string editingId: ""
    // What the level buttons can do with the current row; read again when the tree changes.
    property var moves: ({})
    function readMoves() { moves = canEdit && list.currentIndex >= 0 && bookmarks.filter.length === 0 ? bookmarks.moveOptions(list.currentIndex) : ({}) }
    onCanEditChanged: readMoves()

    // ---- actions
    function rowData(row) { return row >= 0 ? bookmarks.get(row) : ({}) }

    function defaultTitle() {
        const selected = view.selectedText.replace(/\s+/g, " ").trim()
        if (selected.length > 0 && selected.length <= 200) return selected
        const loc = view.viewLocation()
        const page = loc.page !== undefined ? loc.page + 1 : view.currentPage
        const labels = view.pageLabels
        return I18n.t("bookmarks.untitled", page >= 1 && page <= labels.length ? labels[page - 1] : page)
    }
    // Ctrl+B and the Bookmark buttons: a bookmark for what the reader shows now.
    function addHere(asChild) {
        if (!canEdit) { problemReported(I18n.t("bookmarks.readOnly." + (bookmarks.statusReason || "storageError"))); return }
        // Row numbers change when the filter goes: follow the bookmark itself.
        const anchor = rowData(list.currentIndex).nodeId
        bookmarks.filter = ""
        const at = anchor !== undefined ? bookmarks.reveal(anchor) : -1
        const row = bookmarks.addBookmark(at, asChild, defaultTitle(), AppState.withZoom(view.viewLocation(), preferences.bookmarkZoom), preferences.bookmarkLook)
        if (row >= 0) {
            list.currentIndex = row
            list.positionViewAtIndex(row, ListView.Contain)
            startRename(row)
        }
    }
    function go(row) {
        const data = rowData(row)
        if (data.page === undefined) return
        const action = bookmarks.actionOf(row)
        if (action.kind === undefined) return
        followRequested(action)
        if (preferences.hideBookmarksAfterUse) preferences.navPanel = ""
    }
    // The bookmark of the place in view.
    function findCurrent() {
        const id = bookmarks.currentId
        bookmarks.filter = ""
        select(bookmarks.reveal(id))
        focusTree()
    }
    function startRename(row) {
        if (!canEdit || row < 0) return
        const data = rowData(row)
        if (data.storage === "locally_hidden" || data.storage === "conflict") {
            problemReported(I18n.t(data.storage === "conflict" ? "bookmarks.refused.resolveFirst" : "bookmarks.refused.unhideFirst"))
            return
        }
        list.currentIndex = row
        editingId = data.nodeId
    }
    function askProperties(row) { properties.ask(row) }
    function finishRename(id, text, accept) {
        if (editingId !== id) return
        editingId = ""
        const row = bookmarks.rowOf(id)
        if (accept && row >= 0 && text.length > 0) select(bookmarks.rename(row, text))
        focusTree()
    }
    function select(row) {
        if (row < 0) return
        list.currentIndex = row
        list.positionViewAtIndex(row, ListView.Contain)
        if (!rowData(row).chosen) bookmarks.choose(row, "only")
    }
    // The keyboard's place moves: alone it chooses the row, with Shift the rows up to it, with Ctrl nothing.
    // As in Windows lists: the next bookmark that begins with what is typed.
    property string typed: ""
    Timer { id: typedTimer; interval: 1000; onTriggered: panel.typed = "" }
    function typedLetter(event) {
        return event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier) || event.text.trim().length === 0 && typed.length === 0
               || event.text < " " ? "" : event.text
    }
    function typeAhead(letter) {
        const again = typed === letter   // the same letter goes from one to the next
        if (!again) typed += letter
        typedTimer.restart()
        const wanted = I18n.fold(typed)
        const from = Math.max(0, list.currentIndex) + (typed.length === 1 ? 1 : 0)
        for (let i = 0; i < list.count; ++i) {
            const row = (from + i) % list.count
            if (I18n.fold(rowData(row).title).startsWith(wanted)) { step(row, 0); return }
        }
    }
    function step(row, modifiers) {
        const to = Math.max(0, Math.min(list.count - 1, row))
        if (list.count === 0) return
        list.currentIndex = to
        list.positionViewAtIndex(to, ListView.Contain)
        if (modifiers & Qt.ShiftModifier) bookmarks.choose(to, "range")
        else if (!(modifiers & Qt.ControlModifier)) bookmarks.choose(to, "only")
    }
    function focusTree() {
        list.forceActiveFocus()
        if (list.currentItem) list.currentItem.forceActiveFocus()
    }
    function removeCurrent() {
        const row = list.currentIndex
        if (row < 0) return
        select(bookmarks.remove(row))
    }
    // Opens a bookmark and everything under it (Foxit and Windows trees: *).
    function expandBranch(row) {
        const start = rowData(row)
        if (!start.hasChildren) return
        bookmarks.setExpanded(row, true)
        for (let r = row + 1; r < list.count; ++r) {
            const d = rowData(r)
            if (d.depth <= start.depth) break
            if (d.hasChildren && !d.expanded) bookmarks.setExpanded(r, true)
        }
    }
    // Closes a bookmark and everything under it (/).
    function collapseBranch(row) {
        const start = rowData(row)
        let last = row
        while (last + 1 < list.count && rowData(last + 1).depth > start.depth) ++last
        for (let r = last; r >= row; --r) {
            const d = rowData(r)
            if (d.hasChildren && d.expanded) bookmarks.setExpanded(r, false)
        }
    }

    function openMenu(row, x, y, item) {
        if (row < 0) { panelMenu.popup(item || list, x, y); return }
        list.currentIndex = row
        if (!rowData(row).chosen) bookmarks.choose(row, "only")
        rowMenu.row = -1 // read the bookmark again, also when it is the same row
        rowMenu.row = row
        rowMenu.popup(item || list, x, y)
    }

    Connections {
        target: panel.bookmarks
        function onRefused(reason) {
            if (reason === "busy" || reason === "unchanged" || reason === "nothingToUndo" || reason === "nothingToRedo") return
            const known = ["readOnly", "atTop", "atBottom", "atTopLevel", "nothingToIndentInto", "unhideFirst",
                           "resolveFirst", "containsSourceNodes", "cycle", "tooDeep", "tooManyNodes", "badTitle",
                           "historyStale", "nothingNew", "findActive", "badTarget"]
            panel.problemReported(I18n.t("bookmarks.refused." + (known.indexOf(reason) >= 0 ? reason : "other")))
        }
        function onDataChanged() { Qt.callLater(panel.readMoves) }
        function onReloaded() { panel.toastRequested(I18n.t("bookmarks.reloaded")) }
        // The field always shows the filter, however it was set.
        function onFilterChanged() { if (findField.text !== panel.bookmarks.filter) findField.text = panel.bookmarks.filter }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- header: the title on its own line, the commands under it (Foxit's
        // bookmark pane), so neither is cut short in a narrow panel.
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            Layout.topMargin: Theme.xs
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("panel.bookmarks")
            color: Theme.ink
            elide: Text.ElideRight
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontBody
        }
        Flow { // on two lines where the panel is narrow
            Layout.fillWidth: true
            Layout.leftMargin: Theme.xs // all nine on one line at the usual width
            Layout.bottomMargin: 2
            AtlasToolButton {
                iconName: "bookmark_add"
                text: I18n.t("bookmarks.add")
                shortcutHint: "Ctrl+B"
                enabled: panel.canEdit
                onClicked: panel.addHere(false)
            }
            AtlasToolButton {
                iconName: "delete"
                text: I18n.t("bookmarks.delete")
                shortcutHint: "Delete"
                enabled: panel.canEdit && list.currentIndex >= 0
                onClicked: panel.removeCurrent()
            }
            AtlasToolButton {
                iconName: "text_indent_decrease"
                mirrorIcon: true
                text: I18n.t("bookmarks.outdent")
                shortcutHint: panel.mirrored ? "Alt+Shift+Right" : "Alt+Shift+Left"
                enabled: panel.moves.outdent === true
                onClicked: panel.select(panel.bookmarks.outdent(list.currentIndex))
            }
            AtlasToolButton {
                iconName: "text_indent_increase"
                mirrorIcon: true
                text: I18n.t("bookmarks.indent")
                shortcutHint: panel.mirrored ? "Alt+Shift+Left" : "Alt+Shift+Right"
                enabled: panel.moves.indent === true
                onClicked: panel.select(panel.bookmarks.indent(list.currentIndex))
            }
            AtlasToolButton {   // one button: collapse when anything is open, else expand
                iconName: panel.bookmarks.anyExpanded ? "text_bullet_list" : "text_bullet_list_tree"
                text: panel.bookmarks.anyExpanded ? I18n.t("bookmarks.collapseAll") : I18n.t("bookmarks.expandAll")
                enabled: panel.bookmarks.totalCount > 0 && panel.bookmarks.filter.length === 0
                onClicked: panel.bookmarks.anyExpanded ? panel.bookmarks.collapseAll() : panel.bookmarks.expandAll()
            }
            AtlasToolButton {
                iconName: "my_location"
                text: I18n.t("bookmarks.findCurrent")
                enabled: panel.bookmarks.currentId.length > 0
                onClicked: panel.findCurrent()
            }
            AtlasToolButton {
                iconName: "font_increase"
                text: I18n.t("bookmarks.textLarger")
                enabled: panel.textSize < 32
                onClicked: panel.zoomText(1)
            }
            AtlasToolButton {
                iconName: "font_decrease"
                text: I18n.t("bookmarks.textSmaller")
                enabled: panel.textSize > 10
                onClicked: panel.zoomText(-1)
            }
            AtlasToolButton {
                id: optionsButton
                iconName: "more_horizontal"
                text: I18n.t("bookmarks.options")
                enabled: panel.bookmarks.status !== "none"
                onClicked: panelMenu.popup(optionsButton, 0, height)
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        // ---- find
        AtlasSearchField {
            id: findField
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            implicitHeight: (Theme.touch ? 36 : 28) + Theme.scriptExtra
            visible: panel.bookmarks.totalCount > 0
            // Hidden when the last bookmark goes (an undo, say): give the keyboard to the panel.
            onVisibleChanged: if (!visible && activeFocus) { focus = false; panel.forceActiveFocus() }
            placeholderText: I18n.t("bookmarks.find")
            Accessible.name: I18n.t("bookmarks.find")
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            font.pixelSize: Theme.fontBody
            onTextChanged: panel.bookmarks.filter = text
            Keys.onEscapePressed: (event) => {
                if (text.length > 0) clear()
                else list.forceActiveFocus()
            }
            Keys.onDownPressed: { list.forceActiveFocus(); panel.step(0, 0) }
            Keys.onReturnPressed: if (list.count > 0) panel.go(0)
        }

        // ---- notices
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            visible: notice.text.length > 0
            implicitHeight: noticeRow.implicitHeight + Theme.sm * 2
            radius: Theme.radiusSmall
            color: panel.bookmarks.outlineChangedOutside ? Theme.warningSoft : Theme.rail
            RowLayout {
                id: noticeRow
                anchors.fill: parent
                anchors.margins: Theme.sm
                spacing: Theme.sm
                IconImage {
                    Layout.alignment: Qt.AlignTop
                    source: Theme.icon(panel.bookmarks.outlineChangedOutside ? "warning" : "info")
                    sourceSize.width: 16; sourceSize.height: 16
                    color: panel.bookmarks.outlineChangedOutside ? Theme.warning : Theme.muted
                }
                Label {
                    id: notice
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignLeft
                    color: Theme.ink
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontCaption
                    text: panel.bookmarks.saving ? I18n.t("save.saving")
                          : panel.bookmarks.status === "readOnly"
                          ? panel.readOnlyMessage()
                          : panel.bookmarks.outlineChangedOutside && !panel.bookmarks.reconcileInfo.held
                            ? I18n.t("bookmarks.outlineChanged") : ""
                }
            }
        }
        // N5.4: the PDF's bookmarks changed outside Atlas and were reconciled
        // (or wait for the reader because most of them are gone).
        Rectangle {
            id: reconcileNotice
            readonly property var info: panel.bookmarks.reconcileInfo
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            visible: info.done !== undefined
            implicitHeight: reconcileColumn.implicitHeight + Theme.sm * 2
            radius: Theme.radiusSmall
            color: info.held || info.conflicts > 0 ? Theme.warningSoft : Theme.rail
            ColumnLayout {
                id: reconcileColumn
                anchors.fill: parent
                anchors.margins: Theme.sm
                spacing: Theme.sm
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    IconImage {
                        Layout.alignment: Qt.AlignTop
                        source: Theme.icon(reconcileNotice.info.held || reconcileNotice.info.conflicts > 0 ? "warning" : "arrow_sync")
                        sourceSize.width: 16; sourceSize.height: 16
                        color: reconcileNotice.info.held || reconcileNotice.info.conflicts > 0 ? Theme.warning : Theme.muted
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignLeft
                        color: Theme.ink
                        font.family: I18n.uiFamily
                        font.pixelSize: Theme.fontCaption
                        text: {
                            const info = reconcileNotice.info
                            if (info.held === "largeRemoval") return I18n.t("reconcile.largeRemoval", info.removed)
                            if (info.held) return I18n.t("bookmarks.outlineChanged")
                            let text = I18n.t("reconcile.done", info.added || 0, info.updated || 0, info.removed || 0)
                            if (info.conflicts > 0) text += " " + I18n.t("reconcile.conflicts", info.conflicts)
                            return text
                        }
                    }
                    AtlasToolButton {
                        Layout.alignment: Qt.AlignTop
                        visible: !reconcileNotice.info.held
                        iconSize: 12
                        iconName: "dismiss"
                        text: I18n.t("action.close")
                        onClicked: panel.bookmarks.dismissReconcileInfo()
                    }
                }
                AtlasButton {
                    visible: reconcileNotice.info.held === "largeRemoval"
                    text: I18n.t("reconcile.follow")
                    enabled: panel.bookmarks.editable && !panel.bookmarks.busy
                    onClicked: panel.bookmarks.followPdf()
                }
            }
        }

        AtlasButton {
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            visible: panel.bookmarks.statusReason === "recoveryRequired"
            enabled: !panel.bookmarks.saving
            text: I18n.t("recovery.review")
            onClicked: panel.recoveryRequested()
        }
        AtlasButton {
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            visible: panel.bookmarks.statusReason === "differentBook"
            text: I18n.t("different.choose")
            onClicked: panel.differentBookRequested()
        }

        Label {
            Layout.fillWidth: true
            Layout.margins: Theme.md
            visible: text.length > 0
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignLeft
            color: Theme.muted
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontCaption
            text: panel.bookmarks.status === "loading" ? ""
                  : panel.bookmarks.totalCount === 0
                    ? (panel.canEdit ? I18n.t("bookmarks.empty")
                       : panel.bookmarks.statusReason === "outlineUnsupported" ? "" : I18n.t("bookmarks.none"))
                  : panel.bookmarks.filter.length > 0 && list.count === 0 ? I18n.t("bookmarks.noMatches") : ""
        }
        AtlasSpinner {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.md
            busy: panel.bookmarks.status === "loading" || (panel.view && !panel.view.textReady)
            Accessible.name: I18n.t("panel.loadingBookmarks")
        }

        // ---- the tree
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: false
            highlightMoveDuration: 0
            model: panel.bookmarks
            currentIndex: -1
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.Tree
            Accessible.name: I18n.t("panel.bookmarks")
            TapHandler {   // the empty space under the bookmarks
                acceptedButtons: Qt.RightButton
                onTapped: (point) => { if (list.itemAt(point.position.x, point.position.y + list.contentY) === null) panel.openMenu(-1, point.position.x, point.position.y, list) }
            }
            // Ctrl+wheel and touchpad pinch change the text size, as in Foxit.
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                onWheel: (event) => {
                    panel.wheelRest += event.angleDelta.y
                    const steps = Math.trunc(panel.wheelRest / 120)
                    if (steps !== 0) { panel.zoomText(steps); panel.wheelRest -= steps * 120 }
                }
            }
            PinchHandler {
                target: null
                property int startSize: panel.textSize
                onActiveChanged: if (active) startSize = panel.textSize
                onActiveScaleChanged: if (active) preferences.bookmarkTextSize = Math.round(startSize * activeScale)
            }

            onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) panel.step(0, 0)

            onCurrentIndexChanged: panel.readMoves()
            // These keys belong to the page while it is read; here they are the list's.
            Keys.onShortcutOverride: (event) => {
                const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                event.accepted = ctrl && (event.key === Qt.Key_A || event.key === Qt.Key_X || event.key === Qt.Key_V && panel.bookmarks.hasCut)
                                 || panel.typedLetter(event).length > 0 // letters look for a bookmark here, not for a tool
                                 || event.key === Qt.Key_Escape && (panel.bookmarks.hasCut || panel.bookmarks.chosenCount > 1)
            }
            Keys.onPressed: (event) => {
                const row = currentIndex
                const alt = event.modifiers & Qt.AltModifier   // with Shift, as in Word's outline; alone it is Previous View
                const ctrl = event.modifiers & Qt.ControlModifier
                const shift = event.modifiers & Qt.ShiftModifier
                const forward = panel.mirrored ? Qt.Key_Left : Qt.Key_Right   // deeper
                const back = panel.mirrored ? Qt.Key_Right : Qt.Key_Left       // shallower
                const data = panel.rowData(row)
                let handled = true
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) panel.go(row)
                else if (event.key === Qt.Key_F2) panel.startRename(row)
                else if (event.key === Qt.Key_Delete) panel.removeCurrent()
                else if (ctrl && !alt && !shift && event.key === Qt.Key_A) panel.bookmarks.chooseAll()
                else if (ctrl && !alt && event.key === Qt.Key_Space) panel.bookmarks.choose(row, "toggle")
                else if (ctrl && !alt && !shift && event.key === Qt.Key_X) panel.bookmarks.cut(row)
                else if (ctrl && !alt && event.key === Qt.Key_V && panel.bookmarks.hasCut) panel.select(panel.bookmarks.paste(row, shift !== 0))
                else if (event.key === Qt.Key_Escape && panel.bookmarks.hasCut) panel.bookmarks.cancelCut()
                else if (event.key === Qt.Key_Escape && panel.bookmarks.chosenCount > 1) panel.bookmarks.choose(row, "only")
                else if (!alt && event.key === Qt.Key_Up) panel.step(row - 1, event.modifiers)
                else if (!alt && event.key === Qt.Key_Down) panel.step(row + 1, event.modifiers)
                else if (!alt && !ctrl && event.key === Qt.Key_PageUp) panel.step(row - Math.max(1, Math.floor(height / panel.rowHeight) - 1), event.modifiers)
                else if (!alt && !ctrl && event.key === Qt.Key_PageDown) panel.step(row + Math.max(1, Math.floor(height / panel.rowHeight) - 1), event.modifiers)
                else if (alt && shift && event.key === Qt.Key_Up) panel.select(panel.bookmarks.moveUp(row))
                else if (alt && shift && event.key === Qt.Key_Down) panel.select(panel.bookmarks.moveDown(row))
                else if (alt && shift && event.key === forward) panel.select(panel.bookmarks.indent(row))
                else if (alt && shift && event.key === back) panel.select(panel.bookmarks.outdent(row))
                else if (!alt && event.key === forward) {
                    if (data.hasChildren && !data.expanded) panel.bookmarks.setExpanded(row, true)
                    else if (data.hasChildren) panel.step(row + 1, 0)
                } else if (!alt && event.key === back) {
                    if (data.expanded) panel.bookmarks.setExpanded(row, false)
                    else {   // go to the parent row
                        for (let r = row - 1; r >= 0; --r)
                            if (panel.rowData(r).depth < data.depth) { panel.step(r, 0); break }
                    }
                }
                // Foxit's tree keys: - collapses, * expands everything under the
                // bookmark, Shift+* expands all, / collapses everything under it.
                else if (!ctrl && !alt && event.key === Qt.Key_Minus && data.hasChildren) panel.bookmarks.setExpanded(row, false)
                else if (!ctrl && !alt && event.key === Qt.Key_Asterisk && shift && (event.modifiers & Qt.KeypadModifier)) panel.bookmarks.expandAll()
                else if (!ctrl && !alt && event.key === Qt.Key_Asterisk) panel.expandBranch(row)
                else if (!ctrl && !alt && event.key === Qt.Key_Slash) panel.collapseBranch(row)
                else if (event.key === Qt.Key_Home) panel.step(0, event.modifiers)
                else if (event.key === Qt.Key_End) panel.step(count - 1, event.modifiers)
                else if (AppState.isMenuKey(event)) {
                    const item = itemAtIndex(row)
                    panel.openMenu(row, item ? item.width / 2 : 0, item ? item.height : 0, item)
                }
                else if (panel.typedLetter(event).length > 0) panel.typeAhead(event.text)
                else handled = false
                event.accepted = handled
            }

            delegate: AbstractButton {
                id: row
                required property int index
                required property string nodeId
                required property string title
                required property int depth
                required property bool hasChildren
                required property bool expanded
                required property string storage
                required property int page
                required property var breadcrumb
                required property string match
                required property var found
                required property bool fromPdf
                required property string titleColor
                required property bool bold
                required property bool italic
                required property bool chosen
                required property bool cut

                readonly property bool current: nodeId === panel.bookmarks.currentId
                readonly property bool editing: nodeId === panel.editingId
                readonly property bool marked: storage !== "embedded"
                readonly property bool filtering: panel.bookmarks.filter.length > 0
                // Deep levels stop moving in once the title would have under 110 px left;
                // the level is still in the tooltip and for screen readers.
                readonly property real indent: 4 + Math.min(depth * 14, Math.max(0, width - 154))
                // Arrow and icon centre on the title's first line.
                readonly property real lineCenter: editing ? panel.rowHeight / 2
                                                           : column.y + titleText.implicitHeight / 2

                width: ListView.view.width
                implicitHeight: Math.max(panel.rowHeight, column.implicitHeight + 4)
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                // The row as screen readers see it: a tree item. Open/closed is a
                // native state (src/app/accessibility/TreeItemAccessible), so
                // Narrator announces it and can expand/collapse; level, page and
                // storage state are in the description.
                readonly property bool a11yTreeRow: true
                function a11yToggle() { panel.bookmarks.toggle(index) }
                onExpandedChanged: atlasAccessibility.expandedChanged(row)
                readonly property string a11yDescription: [
                    I18n.t("bookmarks.levelA11y", depth + 1),
                    page >= 0 ? I18n.t("panel.pageA11y", AppState.pageLabel(panel.view, page + 1)) : "",
                    marked ? I18n.t("bookmarks.state." + storage) : "",
                    cut ? I18n.t("bookmarks.isCut") : ""
                ].filter(s => s.length > 0).join(", ")
                Accessible.role: Accessible.TreeItem
                Accessible.name: title
                Accessible.description: a11yDescription
                Accessible.selectable: true
                Accessible.selected: chosen
                Accessible.focusable: true
                Accessible.focused: ListView.isCurrentItem && list.activeFocus
                Accessible.onPressAction: { panel.step(index, 0); panel.go(index) }

                property int held: Qt.NoModifier // the keys held while clicking
                onPressed: held = Application.keyboardModifiers & (Qt.ControlModifier | Qt.ShiftModifier)
                onClicked: {
                    list.forceActiveFocus()
                    list.currentIndex = index
                    if (held !== Qt.NoModifier) { panel.bookmarks.choose(index, held & Qt.ShiftModifier ? "range" : "toggle"); return }
                    panel.step(index, 0)
                    panel.go(index)
                }
                onDoubleClicked: if (held === Qt.NoModifier) panel.startRename(index) // the arrow opens and closes
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => panel.openMenu(row.index, point.position.x, point.position.y, row)
                }
                HoldTap { onHeld: (point) => panel.openMenu(row.index, point.x, point.y, row) }

                background: Rectangle {
                    readonly property bool focused: list.activeFocus && row.ListView.isCurrentItem
                    readonly property bool marked: row.chosen && (list.activeFocus || panel.bookmarks.chosenCount > 1)
                    color: marked || row.current ? Theme.selectedRow : row.hovered ? Theme.hover : "transparent"
                    // The ring shows where the keyboard is, never after a click.
                    border.width: focused && (atlasAccessibility.keyboardInUse || Theme.highContrast) ? 1 : 0
                    border.color: Theme.focusRing
                    Rectangle {   // current-page marker: shape, not colour alone
                        visible: row.current
                        width: 3
                        height: parent.height
                        color: Theme.accent
                        x: panel.mirrored ? parent.width - width : 0
                    }
                }

                opacity: cut ? 0.5 : 1 // as Windows shows what was cut
                contentItem: Item {
                    AtlasIconButton {
                        id: arrow
                        x: panel.mirrored ? parent.width - width - row.indent : row.indent
                        y: row.lineCenter - height / 2
                        implicitWidth: 20; implicitHeight: Theme.touch ? 40 : 24; iconSize: Theme.touch ? 16 : 12; cornerRadius: Theme.radiusSmall
                        visible: row.hasChildren
                        focusPolicy: Qt.NoFocus
                        // Explicit per direction: the tree's arrows follow the interface,
                        // never the direction of the title next to them.
                        iconName: row.expanded ? "chevron_down" : panel.mirrored ? "chevron_left" : "chevron_right"
                        mirrorIcon: false
                        text: row.expanded ? I18n.t("bookmarks.collapse") : I18n.t("bookmarks.expand")
                        onClicked: panel.bookmarks.toggle(row.index)
                    }
                    IconImage {
                        id: stateIcon
                        x: panel.mirrored ? parent.width - width - row.indent - 20 : row.indent + 20
                        y: row.lineCenter - height / 2
                        // Every row has an icon, as in Foxit and Acrobat: the bookmark mark,
                        // or the storage state when it is not simply in the PDF.
                        width: 14
                        height: 14
                        sourceSize.width: 14; sourceSize.height: 14
                        source: !row.marked ? Theme.icon("bookmark")
                              : Theme.icon(row.storage === "local_only" ? "desktop"
                                         : row.storage === "pending_embed" ? "arrow_sync"
                                         : row.storage === "local_override" ? "edit"
                                         : row.storage === "locally_hidden" ? "eye_off" : "warning")
                        color: row.storage === "conflict" ? Theme.warning : Theme.muted
                        HoverHandler { id: stateHover }
                        ToolTip.visible: stateHover.hovered
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: row.marked ? I18n.t("bookmarks.state." + row.storage) : ""
                    }
                    Column {
                        id: column
                        readonly property real start: row.indent + 20 + 20
                        anchors.left: parent.left
                        anchors.leftMargin: start
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.sm
                        y: row.editing ? (panel.rowHeight - titleEdit.height) / 2 : Math.max(2, Math.round((panel.rowHeight - titleText.implicitHeight) / 2))
                        spacing: 0
                        Text {
                            id: titleText
                            width: parent.width
                            visible: !row.editing
                            readonly property bool marked: row.found.match !== undefined
                            text: marked ? I18n.marked(row.found, row.bold) : I18n.contentIn(row.title, I18n.listFamily(row.title))
                            textFormat: marked ? Text.StyledText : Text.PlainText
                            font.family: I18n.listFamily(row.title)
                            font.pixelSize: panel.titleSize(row.title)
                            // The Arabic and Urdu fonts have no italic face, and asking for a
                            // face a font lacks makes Qt read every installed font on Windows.
                            font.italic: (row.italic || row.storage === "locally_hidden") && I18n.listFamily(row.title) === I18n.systemFamily
                            font.weight: row.bold ? Font.DemiBold : Font.Normal
                            color: row.storage === "locally_hidden" ? Theme.muted
                                 : row.titleColor.length > 0 ? Theme.readable(Qt.color(row.titleColor), Theme.panel) : Theme.ink
                            // Foxit's Wrap Long Bookmarks: the whole title on as many lines as it needs.
                            wrapMode: preferences.wrapBookmarks ? Text.Wrap : Text.NoWrap
                            maximumLineCount: preferences.wrapBookmarks ? 1000 : 1
                            elide: preferences.wrapBookmarks ? Text.ElideNone : Text.ElideRight
                            // As in Foxit, a title sits at the edge its own script starts
                            // from: Urdu and Arabic titles on the right, English on the left,
                            // in every interface language.
                            LayoutMirroring.enabled: false
                            horizontalAlignment: /[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFF]/.test(row.title)
                                                 ? Text.AlignRight : Text.AlignLeft
                            HoverHandler { id: titleHover; enabled: titleText.truncated }
                            ToolTip.visible: titleHover.hovered && titleText.truncated
                            ToolTip.delay: Theme.tipDelay
                            ToolTip.text: row.title
                        }
                        Text {
                            width: parent.width
                            visible: row.filtering && !row.editing && (row.breadcrumb.length > 0 || row.match === "notes" || row.match === "tag")
                            text: {
                                const parts = []
                                if (row.breadcrumb.length > 0) parts.push(row.breadcrumb.join(" › "))
                                if (row.match === "notes") parts.push(I18n.t("bookmarks.matchNotes"))
                                if (row.match === "tag") parts.push(I18n.t("bookmarks.matchTag"))
                                return I18n.content(parts.join(" · "))
                            }
                            textFormat: Text.PlainText
                            font.family: I18n.listFamily(text)
                            font.pixelSize: Math.min(panel.textSize, Math.max(Theme.fontCaption, panel.textSize - 2))
                            color: Theme.muted
                            elide: Text.ElideMiddle
                            horizontalAlignment: Text.AlignLeft
                        }
                        TextField {
                            id: titleEdit
                            ContextMenu.menu: AtlasTextMenu { id: titleMenu; editor: titleEdit }
                            width: parent.width
                            visible: row.editing
                            height: panel.rowHeight - 2
                            padding: 2
                            leftPadding: 4
                            rightPadding: 4
                            color: Theme.ink
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.accentText
                            font.family: I18n.listFamily(text)
                            font.pixelSize: panel.titleSize(text)
                            Accessible.name: I18n.t("bookmarks.renameField")
                            background: Rectangle { color: Theme.raised; border.width: Theme.fieldFocusLine; border.color: Theme.focusRing; radius: Theme.radiusSmall }
                            // When it closes it must give focus up: it stayed the list's
                            // focused item while hidden, so Delete, Ctrl+Z and the arrow
                            // keys did nothing after naming a bookmark.
                            onVisibleChanged: {
                                if (visible) { text = row.title; selectAll(); forceActiveFocus() }
                                else focus = false
                            }
                            Keys.onReturnPressed: panel.finishRename(row.nodeId, text, true)
                            Keys.onEnterPressed: panel.finishRename(row.nodeId, text, true)
                            Keys.onEscapePressed: panel.finishRename(row.nodeId, text, false)
                            onActiveFocusChanged: if (!activeFocus && row.editing && !titleMenu.visible) panel.finishRename(row.nodeId, text, true)
                        }
                    }
                }
                ToolTip.visible: hovered && titleText.truncated && !stateHover.hovered
                ToolTip.delay: Theme.tipDelay
                ToolTip.text: title
            }
        }

        // ---- hidden bookmarks count (quiet; only when some are hidden)
        AbstractButton {
            Layout.fillWidth: true
            visible: panel.bookmarks.hiddenCount > 0
            implicitHeight: Math.max(24, hiddenLabel.implicitHeight + 6)
            hoverEnabled: true
            Accessible.role: Accessible.CheckBox
            Accessible.name: I18n.t("bookmarks.showHidden")
            Accessible.checked: panel.bookmarks.showHidden
            onClicked: panel.bookmarks.showHidden = !panel.bookmarks.showHidden
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            background: Rectangle {
                color: parent.down ? Theme.pressed : parent.hovered ? Theme.hover : "transparent"
                border.width: Theme.markWidth(parent.visualFocus, panel.bookmarks.showHidden, parent.hovered)
                border.color: Theme.markColor(parent.visualFocus)
            }
            contentItem: RowLayout {
                spacing: Theme.xs
                IconImage {
                    Layout.leftMargin: Theme.md
                    source: Theme.icon(panel.bookmarks.showHidden ? "eye" : "eye_off")
                    sourceSize.width: 14; sourceSize.height: 14
                    color: Theme.muted
                }
                Label {
                    id: hiddenLabel
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: panel.bookmarks.hiddenCount === 1 ? I18n.t("bookmarks.hiddenCount.one", 1)
                                                              : I18n.t("bookmarks.hiddenCount.other", panel.bookmarks.hiddenCount)
                    color: Theme.muted
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
                }
            }
        }
    }

    // ---- bookmark menu (right-click, Shift+F10, Menu key, Options button)
    AtlasMenu {
        id: rowMenu
        property int row: -1
        readonly property var data: row >= 0 ? panel.rowData(row) : ({})
        readonly property bool hasRow: row >= 0 && data.nodeId !== undefined
        readonly property var moves: row >= 0 ? panel.bookmarks.moveOptions(row) : ({})
        readonly property bool frozen: data.storage === "locally_hidden" || data.storage === "conflict"
        readonly property bool changeable: panel.canEdit && hasRow && !frozen
        readonly property bool several: data.chosen === true && panel.bookmarks.chosenCount > 1
        readonly property bool asNew: { // it looks as new ones do
            const look = panel.bookmarks.lookOf(row)
            const usual = preferences.bookmarkLook
            return look.bold === usual.bold && look.italic === usual.italic && look.color === usual.color
        }
        AtlasMenuItem {
            applies: rowMenu.hasRow && !rowMenu.several && (rowMenu.data.page >= 0 || panel.bookmarks.actionOf(rowMenu.row).kind !== undefined)
            text: I18n.t("bookmarks.goTo") + "\tEnter"
            onTriggered: panel.go(rowMenu.row)
        }
        AtlasMenuSeparator {}
        // N5.4 conflicts: the reader decides.
        AtlasMenuItem {
            applies: panel.canEdit && !rowMenu.several && rowMenu.data.storage === "conflict"
            text: I18n.t("reconcile.keepMine")
            onTriggered: panel.select(panel.bookmarks.resolveConflict(rowMenu.row, true))
        }
        AtlasMenuItem {
            applies: panel.canEdit && !rowMenu.several && rowMenu.data.storage === "conflict" && rowMenu.data.fromPdf === true
            text: I18n.t("reconcile.takePdf")
            onTriggered: panel.select(panel.bookmarks.resolveConflict(rowMenu.row, false))
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: panel.canEdit; iconName: "bookmark_add"; text: I18n.t("bookmarks.add") + "\tCtrl+B"; onTriggered: panel.addHere(false) }
        AtlasMenuItem { applies: rowMenu.changeable && !rowMenu.several; text: I18n.t("bookmarks.addChild"); onTriggered: panel.addHere(true) }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: rowMenu.changeable; iconName: "cut"; text: I18n.t("action.cut") + "\tCtrl+X"; onTriggered: panel.bookmarks.cut(rowMenu.row) }
        AtlasMenuItem { applies: rowMenu.changeable && panel.bookmarks.hasCut; iconName: "clipboard"; text: I18n.t("bookmarks.pasteAfter") + "\tCtrl+V"; onTriggered: panel.select(panel.bookmarks.paste(rowMenu.row, false)) }
        AtlasMenuItem { applies: rowMenu.changeable && panel.bookmarks.hasCut; text: I18n.t("bookmarks.pasteUnder") + "\tCtrl+Shift+V"; onTriggered: panel.select(panel.bookmarks.paste(rowMenu.row, true)) }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: rowMenu.changeable && !rowMenu.several; iconName: "edit"; text: I18n.t("bookmarks.rename") + "\tF2"; onTriggered: panel.startRename(rowMenu.row) }
        AtlasMenuItem { applies: rowMenu.changeable && !rowMenu.several; text: I18n.t("bookmarks.setDestination"); onTriggered: panel.select(panel.bookmarks.setDestination(rowMenu.row, panel.view.viewLocation())) }
        AtlasMenu {
            title: I18n.t("bookmarks.move")
            applies: panel.canEdit && !rowMenu.several && (rowMenu.moves.up === true || rowMenu.moves.down === true || rowMenu.moves.indent === true || rowMenu.moves.outdent === true)
            AtlasMenuItem { iconName: "arrow_up"; text: I18n.t("bookmarks.moveUp") + "\tAlt+Shift+Up"; enabled: rowMenu.moves.up === true; onTriggered: panel.select(panel.bookmarks.moveUp(rowMenu.row)) }
            AtlasMenuItem { iconName: "arrow_down"; text: I18n.t("bookmarks.moveDown") + "\tAlt+Shift+Down"; enabled: rowMenu.moves.down === true; onTriggered: panel.select(panel.bookmarks.moveDown(rowMenu.row)) }
            AtlasMenuSeparator {}
            AtlasMenuItem { text: I18n.t("bookmarks.indent") + "\t" + (panel.mirrored ? "Alt+Shift+Left" : "Alt+Shift+Right"); enabled: rowMenu.moves.indent === true; onTriggered: panel.select(panel.bookmarks.indent(rowMenu.row)) }
            AtlasMenuItem { text: I18n.t("bookmarks.outdent") + "\t" + (panel.mirrored ? "Alt+Shift+Right" : "Alt+Shift+Left"); enabled: rowMenu.moves.outdent === true; onTriggered: panel.select(panel.bookmarks.outdent(rowMenu.row)) }
        }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            applies: panel.canEdit && rowMenu.hasRow && !rowMenu.frozen
            iconName: rowMenu.data.fromPdf && !rowMenu.several ? "eye_off" : "delete"
            text: (rowMenu.data.fromPdf && !rowMenu.several ? I18n.t("bookmarks.hide") : I18n.t("bookmarks.delete")) + "\tDel"
            onTriggered: panel.select(panel.bookmarks.remove(rowMenu.row))
        }
        AtlasMenuItem {
            applies: rowMenu.changeable && !rowMenu.several && rowMenu.data.hasChildren === true
            text: I18n.t(rowMenu.data.fromPdf ? "bookmarks.hideKeep" : "bookmarks.deleteKeep")
            onTriggered: panel.select(panel.bookmarks.removeKeepingChildren(rowMenu.row))
        }
        AtlasMenuItem {
            applies: panel.canEdit && !rowMenu.several && rowMenu.data.storage === "locally_hidden"
            iconName: "eye"
            text: I18n.t("bookmarks.unhide")
            onTriggered: panel.select(panel.bookmarks.setHidden(rowMenu.row, false))
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: rowMenu.hasRow; iconName: "arrow_export"; text: I18n.t("exchange.exportChosen"); onTriggered: panel.exportRequested(true) }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            applies: rowMenu.changeable && !rowMenu.several && !rowMenu.asNew
            text: I18n.t("bookmarks.lookForNew")
            onTriggered: preferences.bookmarkLook = panel.bookmarks.lookOf(rowMenu.row)
        }
        AtlasMenuItem { applies: rowMenu.changeable; iconName: "options"; text: I18n.t("bookmarks.properties"); onTriggered: panel.askProperties(rowMenu.row) }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: rowMenu.data.hasChildren === true; text: I18n.t("bookmarks.expandBranch") + "\t*"; onTriggered: panel.expandBranch(rowMenu.row) }
        AtlasMenuItem { applies: rowMenu.data.hasChildren === true && rowMenu.data.expanded === true; text: I18n.t("bookmarks.collapseBranch") + "\t/"; onTriggered: panel.collapseBranch(rowMenu.row) }
    }

    BookmarkPropertiesDialog { id: properties; bookmarks: panel.bookmarks; view: panel.view; transientParent: panel.Window.window }

    // The panel's own commands: the options button and the empty space under the list.
    AtlasMenu {
        id: panelMenu
        AtlasMenuItem { applies: panel.canEdit; iconName: "bookmark_add"; text: I18n.t("bookmarks.add") + "\tCtrl+B"; onTriggered: panel.addHere(false) }
        AtlasMenuItem { applies: panel.canEdit; iconName: "text_bullet_list_tree"; text: I18n.t("autoBookmarks.menu"); onTriggered: panel.autoCreateRequested() }
        AtlasMenu {
            title: I18n.t("bookmarks.defaultZoom")
            applies: panel.canEdit
            Repeater {
                model: [{ zoom: "", key: "bookmarks.inheritZoom" }, { zoom: "actual", key: "zoom.actualSize" }, { zoom: "page", key: "zoom.fitPage" },
                        { zoom: "width", key: "zoom.fitWidth" }, { zoom: "visible", key: "zoom.fitVisible" }]
                delegate: AtlasMenuItem {
                    required property var modelData
                    text: I18n.t(modelData.key)
                    choice: true
                    on: preferences.bookmarkZoom === modelData.zoom
                    onTriggered: preferences.bookmarkZoom = modelData.zoom
                }
            }
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: panel.canEdit; iconName: "arrow_import"; text: I18n.t("exchange.import"); onTriggered: panel.importRequested() }
        AtlasMenuItem { applies: panel.bookmarks.totalCount > 0; iconName: "arrow_export"; text: I18n.t("exchange.export"); onTriggered: panel.exportRequested(false) }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: list.count > 0; text: I18n.t("action.selectAll") + "\tCtrl+A"; onTriggered: { list.forceActiveFocus(); panel.bookmarks.chooseAll() } }
        AtlasMenuItem { applies: panel.bookmarks.totalCount > 0 && !panel.bookmarks.anyExpanded; text: I18n.t("bookmarks.expandAll"); onTriggered: panel.bookmarks.expandAll() }
        AtlasMenuItem { applies: panel.bookmarks.anyExpanded; text: I18n.t("bookmarks.collapseAll"); onTriggered: panel.bookmarks.collapseAll() }
        AtlasMenu {
            title: I18n.t("bookmarks.expandTo")
            applies: panel.bookmarks.totalCount > 0 && panel.bookmarks.filter.length === 0
            Repeater {
                model: 4
                delegate: AtlasMenuItem {
                    required property int index
                    text: I18n.t("bookmarks.level", index + 1)
                    onTriggered: panel.bookmarks.expandTo(index + 1)
                }
            }
        }
        AtlasMenuItem { applies: panel.bookmarks.currentId.length > 0; iconName: "my_location"; text: I18n.t("bookmarks.findCurrent"); onTriggered: panel.findCurrent() }
        AtlasMenuItem { applies: panel.canEdit && panel.bookmarks.totalCount > 1; text: I18n.t("bookmarks.sortByPage"); onTriggered: panel.bookmarks.sortByPage() }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            text: I18n.t("bookmarks.hideAfterUse")
            choice: true
            on: preferences.hideBookmarksAfterUse
            onTriggered: preferences.hideBookmarksAfterUse = !on
        }
        AtlasMenuItem {
            text: I18n.t("bookmarks.wrapLong")
            choice: true
            on: preferences.wrapBookmarks
            onTriggered: preferences.wrapBookmarks = !on
        }
        AtlasMenuItem {
            applies: panel.bookmarks.hiddenCount > 0 || panel.bookmarks.showHidden
            text: I18n.t("bookmarks.showHidden")
            choice: true
            on: panel.bookmarks.showHidden
            onTriggered: panel.bookmarks.showHidden = !on
        }
    }
}
