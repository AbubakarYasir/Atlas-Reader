import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import Atlas.Reader

// Comments panel (Foxit: navigation pane, FOXIT_PARITY §3.8.1): every comment of the
// open book in groups, with search, sorting and filters. Choosing a card selects the
// mark on the page, and the other way round. Text is edited and answered in the card.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    required property var comments      // CommentsModel
    required property var pageLabel     // function(one-based page) → printed label
    signal menuRequested(string id, Item from, real x, real y)
    signal exportRequested(string scope)
    signal importRequested()
    // Why comments wait ("differentBook", "recoveryRequired", "recoveredReopen"), or "".
    property string held: ""
    signal differentBookRequested()
    signal recoveryRequested()

    readonly property bool mirrored: LayoutMirroring.enabled
    property string editingId: ""
    property string replyingTo: ""
    readonly property bool filtered: comments.kinds.length > 0 || comments.authors.length > 0 || comments.colors.length > 0
                                     || comments.statuses.length > 0 || comments.checks.length > 0 || comments.words.length > 0 || comments.days > 0

    color: Theme.panel
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.chromeLine }

    function edit(id) {
        replyingTo = ""
        show(id)
        editingId = id
    }
    function reply(id) {
        editingId = ""
        show(id)
        replyingTo = id
    }
    property var whole: ({})            // the cards whose long words are shown to the end
    function showWhole(id, on) { whole = Object.assign({}, whole, { [id]: on }) }
    property int draftChanges: 0
    function show(id) {
        let row = comments.rowOf(id)
        if (row < 0) { clearFilters(); row = comments.rowOf(id) }
        if (row < 0) return
        list.currentIndex = row
        list.positionViewAtIndex(row, ListView.Contain)
    }
    property var writing: null          // the field with the words of a comment, while it has the keyboard
    function finishWriting() { if (writing) writing.finish() }
    function write(field) { field.forceActiveFocus(); field.cursorPosition = field.length }
    function focusList() { list.forceActiveFocus() }
    readonly property bool listFocused: list.activeFocus
    function openFilter() { filterPopup.open() }
    function nameColor(color) { colorNameLater.get().ask(color) }
    function sortBy(order) { comments.sortBy = order; list.positionViewAtBeginning() }
    function clearFilters() { findField.text = ""; comments.query = ""; clearChoices() }
    function clearChoices() { comments.kinds = []; comments.authors = []; comments.colors = []; comments.statuses = []; comments.checks = []; comments.words = []; comments.days = 0; comments.firstAuthorOnly = false }
    // The next or the one before, in the order of the list and in closed groups too.
    function step(by) {
        const chosen = annotations.selection
        const next = comments.neighbour(chosen.length > 0 ? chosen[by > 0 ? chosen.length - 1 : 0] : "", by)
        if (next.length === 0) return
        view.selectAnnotation(next, true)
        const row = comments.rowOf(next)
        if (row >= 0) { list.currentIndex = row; list.anchor = row; list.positionViewAtIndex(row, ListView.Contain) }
        const about = annotations.info(next)
        view.Accessible.announce([I18n.t("comments.page", AppState.pageLabel(view, about.page + 1)), about.author, about.contents].filter(s => s).join(", "))
    }
    function groupTitle(group) {
        switch (comments.sortBy) {
        case CommentsModel.ByPage: return I18n.t("comments.page", I18n.isolate(pageLabel(parseInt(group))))
        case CommentsModel.ByType: return I18n.t(CommentTools.kind(group).key)
        case CommentsModel.ByAuthor: return group.length > 0 ? I18n.content(group) : I18n.t("comments.noAuthor")
        case CommentsModel.ByDate: {
            if (group.length === 0) return I18n.t("comments.noDate")
            const parts = group.split("-")
            return new Date(parts[0], parts[1] - 1, parts[2]).toLocaleDateString(I18n.locale, Locale.LongFormat)
        }
        case CommentsModel.ByStatus: return I18n.t("comment.status." + group)
        case CommentsModel.ByCheck: return I18n.t("comments.checked." + group)
        default: return group.startsWith("#") ? CommentTools.colorName(group) : "" // a group of the order before, while it changes
        }
    }

    // The card of what is chosen on the page comes into view.
    property string awaited: ""         // chosen, and not in the list yet: a comment just made
    function follow(id) {
        const row = comments.rowOf(id)
        awaited = row < 0 ? id : ""
        if (row >= 0) { list.currentIndex = row; list.positionViewAtIndex(row, ListView.Contain) }
    }
    Connections {
        target: panel.annotations
        enabled: panel.visible
        function onSelectionChanged() { if (panel.annotations.selection.length === 1 && !list.activeFocus) panel.follow(panel.annotations.selection[0]) }
        function onDraftChanged() { ++panel.draftChanges }
    }
    Connections {
        target: panel.comments
        enabled: panel.awaited.length > 0
        function onCountsChanged() { if (panel.comments.rowOf(panel.awaited) >= 0) panel.follow(panel.awaited) }
    }

    component Tool: AtlasToolButton {}

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PanelTitle { text: I18n.t("panel.comments") }
        Flow { // on two lines where the panel is narrow, as in touch mode
            id: tools
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.xs
            Layout.bottomMargin: 2
            Row {
                id: listTools
                Tool {
                    id: sortButton
                    iconName: "arrow_sort"
                    text: I18n.t("comments.sort")
                    enabled: panel.comments.total > 0
                    onClicked: sortMenu.popup(sortButton, 0, height)
                }
                Tool {
                    id: filterButton
                    iconName: "filter"
                    text: I18n.t("comments.filter")
                    choice: true
                    on: panel.filtered
                    enabled: panel.comments.total > 0
                    onClicked: filterPopup.open()
                }
                Tool {
                    iconName: panel.annotations.showAll ? "eye" : "eye_off"
                    text: panel.annotations.showAll ? I18n.t("comments.hideAll") : I18n.t("comments.showAll")
                    shortcutHint: panel.annotations.showAll ? "Ctrl+Shift+8" : "Ctrl+8"
                    enabled: panel.comments.total > 0
                    onClicked: panel.annotations.showAll = !panel.annotations.showAll
                }
                Tool {
                    id: exportButton
                    iconName: "arrow_export"
                    text: I18n.t("comments.export")
                    shortcutHint: "Ctrl+L"
                    enabled: panel.comments.total > 0
                    onClicked: exportMenu.popup(exportButton, 0, height)
                }
                Tool {
                    iconName: panel.comments.anyClosed ? "arrow_expand_all" : "arrow_collapse_all"
                    text: I18n.t(panel.comments.anyClosed ? "bookmarks.expandAll" : "bookmarks.collapseAll")
                    enabled: panel.comments.shown > 0
                    onClicked: panel.comments.collapseAll(!panel.comments.anyClosed)
                }
            }
            Item { width: Math.max(0, Math.floor(tools.width - listTools.width - stepTools.width)); height: 1 }
            Row {
                id: stepTools
                Tool {
                    iconName: "chevron_up"
                    text: I18n.t("comments.previous")
                    shortcutHint: "Shift+F8"
                    enabled: panel.comments.shown > 0
                    onClicked: panel.step(-1)
                }
                Tool {
                    iconName: "chevron_down"
                    text: I18n.t("comments.next")
                    shortcutHint: "F8"
                    enabled: panel.comments.shown > 0
                    onClicked: panel.step(1)
                }
                Label {
                    visible: panel.comments.total > 0
                    text: panel.comments.shown === panel.comments.total ? I18n.isolate(panel.comments.total)
                        : I18n.t("comments.shownOf", panel.comments.shown, panel.comments.total)
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: panel.mirrored ? 0 : Theme.xs
                    leftPadding: panel.mirrored ? Theme.xs : 0
                    Accessible.name: I18n.t("comments.countA11y", panel.comments.shown, panel.comments.total)
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        AtlasSearchField {
            id: findField
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            implicitHeight: (Theme.touch ? 36 : 28) + Theme.scriptExtra
            visible: panel.comments.total > 0
            placeholderText: I18n.t("comments.find")
            Accessible.name: I18n.t("comments.find")
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            font.pixelSize: Theme.fontBody
            onTextChanged: panel.comments.query = text
            Keys.onEscapePressed: if (text.length > 0) clear(); else list.forceActiveFocus()
            Keys.onDownPressed: list.forceActiveFocus()
        }

        // ---- a notice, when something keeps comments from being shown or changed
        PanelNotice {
            id: notice
            Layout.topMargin: findField.visible ? 0 : Theme.sm
            warns: text !== I18n.t("comments.hidden")
            text: panel.held.length > 0 ? I18n.t("bookmarks.readOnly." + panel.held)
                : panel.annotations.status === "storageError" ? I18n.t("comment.refused.storageError")
                : panel.annotations.status === "pdfUnread" ? I18n.t("comments.pdfUnread")
                : panel.annotations.notStored ? I18n.t("comment.refused.notStored")
                : panel.annotations.leftCount > 0 ? I18n.t("comments.left", panel.annotations.leftCount)
                : panel.annotations.unplacedCount > 0 ? I18n.t("comments.unplaced", panel.annotations.unplacedCount)
                : panel.annotations.damagedCount > 0 ? I18n.t("comments.damaged", panel.annotations.damagedCount)
                : panel.annotations.conflictCount > 0 ? I18n.t("comments.conflicts", panel.annotations.conflictCount)
                : !panel.annotations.showAll ? I18n.t("comments.hidden") : ""
            AtlasButton {
                visible: panel.held === "differentBook" || panel.held === "recoveryRequired"
                text: panel.held === "recoveryRequired" ? I18n.t("recovery.review") : I18n.t("different.choose")
                onClicked: panel.held === "recoveryRequired" ? panel.recoveryRequested() : panel.differentBookRequested()
            }
            Flow {
                Layout.fillWidth: true
                visible: panel.held.length === 0 && panel.annotations.leftCount > 0
                spacing: Theme.xs
                AtlasButton { text: I18n.t("comments.keepAll"); enabled: panel.annotations.editable; onClicked: panel.annotations.resolveLeft(true) }
                AtlasButton { text: I18n.t("comments.removeAll"); enabled: panel.annotations.editable; onClicked: panel.annotations.resolveLeft(false) }
            }
            AtlasButton {
                visible: panel.held.length === 0 && panel.annotations.leftCount === 0 && panel.annotations.unplacedCount + panel.annotations.damagedCount > 0
                text: I18n.t("action.close")
                onClicked: if (panel.annotations.unplacedCount > 0) panel.annotations.unplacedCount = 0; else panel.annotations.damagedCount = 0
            }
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
            text: panel.annotations.status === "loading" || panel.annotations.status === "none" ? ""
                : panel.comments.total === 0 ? (notice.text.length > 0 ? "" : I18n.t("comments.empty"))
                : panel.comments.shown > 0 ? ""
                : panel.filtered && findField.text.length > 0 ? I18n.t("comments.noMatchesBoth")
                : I18n.t(panel.filtered ? "comments.noMatchesFilter" : "comments.noMatches")
        }
        AtlasButton {
            Layout.leftMargin: Theme.md
            visible: panel.comments.total > 0 && panel.comments.shown === 0 && (panel.filtered || findField.text.length > 0)
            text: I18n.t(panel.filtered ? "comments.clearFilter" : "search.clear")
            onClicked: panel.clearFilters()
        }
        AtlasSpinner {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.md
            busy: panel.annotations.status === "loading"
            Accessible.name: I18n.t("comments.loading")
        }

        // ---- the list
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            model: panel.comments
            currentIndex: -1
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: I18n.t("panel.comments")
            TapHandler {   // the empty space under the comments
                acceptedButtons: Qt.RightButton
                onTapped: (point) => { if (list.itemAt(point.position.x, point.position.y + list.contentY) === null) panelMenu.popup(list, point.position.x, point.position.y) }
            }
            property int anchor: 0   // where Shift+click and Shift+arrows start
            onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
            function extendTo(row) {
                if (row < 0 || row >= count) return
                currentIndex = row
                positionViewAtIndex(row, ListView.Contain)
                panel.annotations.choose(panel.comments.idsBetween(anchor, row))
            }
            // On the page Ctrl+A takes the text; here it takes the comments.
            Keys.onShortcutOverride: (event) => event.accepted = event.key === Qt.Key_A && event.modifiers === Qt.ControlModifier
            Keys.onPressed: (event) => {
                const card = currentItem
                if (!card) {
                    if (AppState.isMenuKey(event)) { panelMenu.popup(list, 24, 24); event.accepted = true }
                    return
                }
                let used = true
                const shift = (event.modifiers & Qt.ShiftModifier) !== 0
                const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                if (event.key === Qt.Key_A && ctrl) panel.annotations.choose(panel.comments.shownIds())
                else if (shift && event.key === Qt.Key_Down) extendTo(currentIndex + 1)
                else if (shift && event.key === Qt.Key_Up) extendTo(currentIndex - 1)
                else if (ctrl && event.key === Qt.Key_Space && !card.isHeader) card.toggle()
                else if (card.isHeader && (event.key === Qt.Key_Left || event.key === Qt.Key_Right)) {
                    const open = event.key === (panel.mirrored ? Qt.Key_Left : Qt.Key_Right)
                    if (card.collapsed === open) panel.comments.toggleGroup(currentIndex)
                }
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) card.activate()
                else if (card.isHeader && panel.comments.sortBy === CommentsModel.ByColor && (event.key === Qt.Key_F2 || AppState.isMenuKey(event))) colorNameLater.get().ask(card.group)
                else if (event.key === Qt.Key_F2 && card.rowType !== CommentsModel.HeaderRow) card.beginEdit()
                else if (event.key === Qt.Key_Delete && card.rowType !== CommentsModel.HeaderRow) card.remove()
                else if (AppState.isMenuKey(event) && card.rowType !== CommentsModel.HeaderRow) panel.menuRequested(card.annotationId, card, 24, 24)
                else used = false
                event.accepted = used
            }

            delegate: Item {
                id: card
                required property int index
                required property int rowType
                required property string annotationId
                required property string group
                required property int members
                required property bool collapsed
                required property string kind
                required property string author
                required property string contents
                required property string markedText
                required property string date
                required property color markColor
                required property int page
                required property bool isSelected
                required property bool isEditable
                required property bool isConflict
                required property string status
                required property string statusBy
                required property bool isChecked
                required property int depth
                readonly property string statusText: status.length === 0 ? "" : statusBy.length === 0 ? I18n.t("comment.status." + status)
                                                     : I18n.t("comment.statusBy", I18n.t("comment.status." + status), I18n.isolate(statusBy))
                readonly property bool isLeft: isConflict && panel.annotations.info(annotationId).left === true
                readonly property bool isHeader: rowType === CommentsModel.HeaderRow
                readonly property bool isReply: rowType === CommentsModel.ReplyRow
                readonly property bool editing: !isHeader && annotationId.length > 0 && panel.editingId === annotationId
                // On the chosen card a field stands open: for its words, or once it has some for an answer.
                readonly property bool open: isSelected && rowType === CommentsModel.CommentRow && panel.annotations.canEdit && panel.annotations.selection.length === 1
                readonly property bool wordless: contents.length === 0 && isEditable && !CommentTools.isTyped(kind)
                readonly property bool replying: !isHeader && (panel.replyingTo === annotationId || (open && !wordless && !editing && !isConflict))
                readonly property string draft: { panel.draftChanges; return isHeader ? "" : panel.annotations.draftFor(annotationId) }
                readonly property string words: contents.length > 0 ? contents : markedText
                readonly property string kindName: I18n.t(CommentTools.kind(kind).key)

                function toggle() {
                    list.currentIndex = index
                    list.anchor = index
                    panel.annotations.toggleChosen(isReply ? panel.annotations.info(annotationId).talk : annotationId)
                }
                function remove() { if (isSelected) panel.annotations.removeSelected(); else panel.annotations.remove(annotationId) }
                function activate() {
                    list.currentIndex = index
                    list.anchor = index
                    if (isHeader) { panel.comments.toggleGroup(index); return }
                    const target = isReply ? panel.annotations.info(annotationId).talk : annotationId
                    panel.view.selectAnnotation(target, true)
                }
                function beginEdit() { if (isEditable) panel.edit(annotationId) }

                width: ListView.view.width
                height: isHeader ? 28 + Theme.scriptExtra : body.implicitHeight + Theme.sm * 2 + 1
                Accessible.role: Accessible.ListItem
                property bool a11yTreeRow: isHeader // reported as open or folded
                readonly property bool hasChildren: isHeader
                readonly property bool expanded: isHeader && !collapsed
                onExpandedChanged: atlasAccessibility.expandedChanged(card)
                function a11yToggle() { panel.comments.toggleGroup(index) }
                Accessible.name: isHeader ? I18n.t("comments.groupA11y", panel.groupTitle(group), members)
                    : [kindName, author, words, statusText, isChecked ? I18n.t("comments.checked.yes") : "", CommentTools.dateText(date)].filter(s => s.length > 0).join(", ")
                Accessible.selected: isSelected
                Accessible.onPressAction: activate()

                Rectangle {
                    anchors.fill: parent
                    color: card.isHeader ? Theme.rail : card.isSelected ? Theme.selectedRow : hoverCard.hovered ? Theme.hover : "transparent"
                    // The ring shows where the keyboard is, never after a click.
                    readonly property bool ringed: list.activeFocus && card.ListView.isCurrentItem && atlasAccessibility.keyboardInUse
                    border.width: ringed ? 2 : Theme.highContrast && card.isSelected ? 1 : 0
                    border.color: Theme.focusRing
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.spacing }
                }
                HoverHandler { id: hoverCard }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: Qt.ControlModifier
                    enabled: !card.isHeader
                    onTapped: { list.forceActiveFocus(); card.toggle() }
                }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: Qt.ShiftModifier
                    onTapped: { list.forceActiveFocus(); list.extendTo(card.index) }
                }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: Qt.NoModifier
                    onTapped: { list.forceActiveFocus(); card.activate() }
                    onDoubleTapped: if (!card.isHeader) card.beginEdit()
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    enabled: !card.isHeader || panel.comments.sortBy === CommentsModel.ByColor
                    onTapped: (point) => card.askForMenu(point.position)
                }
                HoldTap {
                    enabled: !card.isHeader || panel.comments.sortBy === CommentsModel.ByColor
                    onHeld: (point) => card.askForMenu(point)
                }
                function askForMenu(at) {
                    list.currentIndex = card.index
                    if (card.isHeader) { colorMenu.color = card.group; colorMenu.popup(card, at.x, at.y) }
                    else panel.menuRequested(card.annotationId, card, at.x, at.y)
                }

                RowLayout {   // a group
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sm
                    anchors.rightMargin: Math.max(Theme.md, Theme.scrollBar)
                    visible: card.isHeader
                    spacing: Theme.xs
                    IconImage {
                        source: Theme.icon(!card.collapsed ? "chevron_down" : panel.mirrored ? "chevron_left" : "chevron_right")
                        sourceSize.width: 12; sourceSize.height: 12
                        color: Theme.muted
                    }
                    Rectangle {
                        visible: card.isHeader && panel.comments.sortBy === CommentsModel.ByColor
                        implicitWidth: 14; implicitHeight: 14; radius: Theme.radiusSmall
                        color: visible ? card.group : "transparent"
                        border.width: 1
                        border.color: Theme.controlBorder
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignLeft
                        text: card.isHeader ? panel.groupTitle(card.group) : ""
                        color: Theme.ink
                        elide: Text.ElideRight
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                    }
                    Label { text: card.members; color: Theme.muted; font.pixelSize: Theme.fontCaption }
                }

                RowLayout {   // a comment or a reply
                    id: body
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                    anchors.topMargin: Theme.sm
                    anchors.leftMargin: card.isReply ? Theme.xxl + Math.min(card.depth, 3) * Theme.lg : Theme.md
                    anchors.rightMargin: Theme.scrollBar // the bar never covers the buttons
                    visible: !card.isHeader
                    spacing: Theme.sm
                    Item {   // the icon stays readable; the mark's colour is the bar under it
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: 16; implicitHeight: 21
                        IconImage {
                            readonly property string picture: card.isReply ? "arrow_reply" : CommentTools.kind(card.kind).icon
                            source: Theme.icon(picture)
                            mirror: panel.mirrored && Theme.turnsRound(picture)
                            sourceSize.width: 16; sourceSize.height: 16
                            color: Theme.ink
                        }
                        Rectangle {
                            visible: !card.isReply && card.kind !== "other"
                            anchors.bottom: parent.bottom
                            width: 16; height: 3
                            color: card.markColor
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.xs
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: card.author.length > 0 ? I18n.content(card.author) : card.kindName
                                color: Theme.ink
                                elide: Text.ElideRight
                                font.family: I18n.contentFamily(text)
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.DemiBold
                            }
                            AtlasCheckBox { // ticked with one click, as from the menu
                                topPadding: 2; bottomPadding: 2
                                implicitHeight: Theme.touch ? 28 : 20
                                focusPolicy: Qt.NoFocus
                                opacity: card.isChecked || hoverCard.hovered || card.isSelected ? 1 : 0
                                enabled: panel.annotations.editable
                                checked: card.isChecked
                                Accessible.name: I18n.t("comment.check")
                                onToggled: panel.annotations.setCheckmark(checked, card.annotationId)
                            }
                            Tool {
                                id: more
                                implicitWidth: Theme.touch ? 32 : 22; implicitHeight: Theme.touch ? 28 : 20
                                opacity: hoverCard.hovered || visualFocus || card.isSelected ? 1 : 0
                                focusPolicy: Qt.NoFocus
                                iconName: "more_horizontal"
                                text: I18n.t("action.more")
                                onClicked: { list.currentIndex = card.index; panel.menuRequested(card.annotationId, more, 0, height) }
                            }
                        }
                        Label {
                            id: wordsLabel
                            // Longer than its lines allow. A layout still finding its size cuts words too, and
                            // a button that comes and goes with that would keep it from ever ending.
                            readonly property bool isLong: truncated && height >= implicitHeight
                            Layout.fillWidth: true
                            Layout.minimumHeight: implicitHeight
                            Layout.rightMargin: Theme.sm
                            // A comment with neither a name nor words has its kind as the title already.
                            visible: !(card.editing && card.contents.length > 0) && (card.words.length > 0 || card.author.length > 0)
                            horizontalAlignment: Text.AlignLeft
                            text: card.words.length > 0 ? I18n.content(card.words) : card.kindName
                            // The reader's own words in full ink, words of the book and names of tools quieter.
                            color: card.contents.length > 0 ? Theme.ink : Theme.muted
                            wrapMode: Text.Wrap
                            maximumLineCount: panel.whole[card.annotationId] === true ? 100000 : card.isSelected ? 40 : 4
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            font.family: I18n.contentFamily(text)
                            font.pixelSize: Theme.fontBody
                        }
                        AtlasButton {
                            Layout.fillWidth: true // never wider than the card, so the words keep their width
                            Layout.maximumWidth: implicitWidth
                            visible: wordsLabel.visible && (wordsLabel.isLong || panel.whole[card.annotationId] === true)
                            kind: "quiet"
                            leftPadding: panel.mirrored ? Theme.md : 0
                            rightPadding: panel.mirrored ? 0 : Theme.md
                            text: I18n.t(wordsLabel.isLong ? "comments.showMore" : "comments.showLess")
                            onClicked: panel.showWhole(card.annotationId, wordsLabel.isLong)
                        }
                        Loader {
                            Layout.fillWidth: true
                            Layout.rightMargin: Theme.sm
                            active: card.editing || (card.open && card.wordless)
                            visible: active
                            sourceComponent: WritingField {
                                id: wordsField
                                start: card.contents
                                placeholderText: I18n.t("comment.writeHere")
                                font.pixelSize: Theme.fontBody
                                Component.onCompleted: if (card.editing) panel.write(wordsField)
                                onActiveFocusChanged: panel.writing = activeFocus ? wordsField : null
                                Connections { target: card; function onEditingChanged() { if (card.editing) panel.write(wordsField) } }
                                onKept: (text) => {
                                    if (!CommentTools.isTyped(card.kind)) panel.annotations.setContents(card.annotationId, text)
                                    else if (text.trim().length > 0) panel.view.retype(card.annotationId, text)
                                }
                                onEnded: if (panel.editingId === card.annotationId) panel.editingId = ""
                                onLeaveRequested: list.forceActiveFocus()
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            horizontalAlignment: Text.AlignLeft
                            text: card.statusText
                            color: Theme.ink
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontCaption
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            horizontalAlignment: Text.AlignLeft
                            text: card.isLeft ? I18n.t("comments.leftOne") : card.isConflict ? I18n.t("comments.conflict") : CommentTools.dateText(card.date)
                            color: card.isConflict ? Theme.warning : Theme.muted
                            wrapMode: Text.WordWrap
                            font.pixelSize: Theme.fontCaption
                        }
                        Flow {
                            Layout.fillWidth: true
                            visible: card.isConflict
                            spacing: Theme.xs
                            AtlasButton { text: card.isLeft ? I18n.t("comments.keep") : I18n.t("comments.keepAtlas"); onClicked: panel.annotations.resolve(card.annotationId, true) }
                            AtlasButton { text: card.isLeft ? I18n.t("comments.remove") : I18n.t("comments.keepPdf"); onClicked: panel.annotations.resolve(card.annotationId, false) }
                        }
                        Label {
                            visible: card.draft.trim().length > 0 && !card.replying
                            text: I18n.t("comments.draft")
                            color: Theme.warning
                            font.pixelSize: Theme.fontCaption
                        }
                        Loader {
                            Layout.fillWidth: true
                            Layout.rightMargin: Theme.sm
                            active: card.replying
                            visible: active
                            sourceComponent: WritingField {
                                id: answerField
                                sends: true
                                start: card.draft
                                placeholderText: I18n.t("comment.writeReply")
                                font.pixelSize: Theme.fontBody
                                Component.onCompleted: if (panel.replyingTo === card.annotationId) panel.write(answerField)
                                Connections { target: panel; function onReplyingToChanged() { if (panel.replyingTo === card.annotationId) panel.write(answerField) } }
                                onWritten: (text) => panel.annotations.setDraft(card.annotationId, text)
                                onEnded: if (panel.replyingTo === card.annotationId) panel.replyingTo = ""
                                onSent: (text) => {
                                    if (panel.annotations.reply(card.annotationId, text).length === 0) return
                                    panel.annotations.setDraft(card.annotationId, "")
                                    list.forceActiveFocus()
                                }
                                onLeaveRequested: list.forceActiveFocus()
                            }
                        }
                    }
                }
            }
        }
    }

    Later {
        id: colorNameLater
        NameDialog {   // what one colour of comments means to the reader; empty: its usual name again
            id: colorName
            transientParent: panel.Window.window
            title: I18n.t("comment.nameColorTitle")
            placeholder: CommentTools.usualColorName(swatch)
            property color swatch: "black"
            readonly property string code: String(Qt.rgba(swatch.r, swatch.g, swatch.b, 1)).toLowerCase()
            function ask(value) { swatch = value; askName(preferences.colorNames[code] || "") }
            onNamed: (name) => preferences.colorNames = Object.assign({}, preferences.colorNames, { [code]: name })
            Rectangle {
                width: 20; height: 20; radius: Theme.radiusSmall
                color: colorName.swatch
                border.width: 1
                border.color: Theme.controlBorder
            }
        }
    }
    AtlasMenu {
        id: colorMenu
        property string color: "#000000"
        AtlasMenuItem { text: I18n.t("comment.nameColor") + "\tF2"; onTriggered: colorNameLater.get().ask(colorMenu.color) }
    }
    AtlasMenu {
        id: panelMenu
        AtlasMenuItem { iconName: "arrow_import"; text: I18n.t("comments.import"); onTriggered: panel.importRequested() }
        AtlasMenuItem { iconName: "arrow_export"; text: I18n.t("comments.export") + "\tCtrl+L"; enabled: panel.comments.total > 0; onTriggered: panel.exportRequested("all") }
        AtlasMenuSeparator {}
        AtlasMenuItem {
            iconName: panel.annotations.showAll ? "eye_off" : "eye"
            text: panel.annotations.showAll ? I18n.t("comments.hideAll") + "\tCtrl+Shift+8" : I18n.t("comments.showAll") + "\tCtrl+8"
            enabled: panel.comments.total > 0
            onTriggered: panel.annotations.showAll = !panel.annotations.showAll
        }
    }
    AtlasMenu {
        id: exportMenu
        AtlasMenuItem { text: I18n.t("comments.exportAll") + "\tCtrl+L"; onTriggered: panel.exportRequested("all") }
        AtlasMenuItem { text: I18n.t("comments.exportShown"); enabled: panel.comments.shown > 0 && panel.comments.shown < panel.comments.total; onTriggered: panel.exportRequested("shown") }
        AtlasMenuItem { text: I18n.t("comments.exportSelected"); enabled: panel.annotations.selection.length > 0; onTriggered: panel.exportRequested("selected") }
    }
    AtlasMenu {
        id: sortMenu
        Repeater {
            model: [
                { by: CommentsModel.ByPage, key: "comments.byPage" }, { by: CommentsModel.ByType, key: "comments.byType" },
                { by: CommentsModel.ByAuthor, key: "comments.byAuthor" }, { by: CommentsModel.ByDate, key: "comments.byDate" },
                { by: CommentsModel.ByColor, key: "comments.byColor" }, { by: CommentsModel.ByStatus, key: "comments.byStatus" },
                { by: CommentsModel.ByCheck, key: "comments.byCheck" }
            ]
            delegate: AtlasMenuItem {
                required property var modelData
                text: I18n.t(modelData.key)
                choice: true
                on: panel.comments.sortBy === modelData.by
                onTriggered: panel.sortBy(modelData.by)
            }
        }
        AtlasMenuSeparator {}
        Repeater {   // by date the newest stands first until the reader turns it round
            model: [false, true]
            delegate: AtlasMenuItem {
                required property bool modelData
                readonly property bool byDate: panel.comments.sortBy === CommentsModel.ByDate
                text: I18n.t(byDate ? (modelData ? "comments.oldestFirst" : "comments.newestFirst") : modelData ? "comments.descending" : "comments.ascending")
                choice: true
                on: panel.comments.reversed === modelData
                onTriggered: panel.comments.reversed = modelData
            }
        }
    }

    // What to show. Nothing ticked means everything.
    Popup {
        id: filterPopup
        x: panel.mirrored ? panel.width - width - Theme.sm : Theme.sm
        onAboutToShow: y = filterButton.mapToItem(panel, 0, filterButton.height).y + 2 // where the button is by now
        onOpened: { // on the first choice, which says where one is
            const first = filterScroll.nextItemInFocusChain()
            if (first) first.forceActiveFocus(Qt.PopupFocusReason)
        }
        width: Math.max(220, panel.width - Theme.sm * 2)
        padding: Theme.md
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        height: Math.min(implicitHeight, panel.height - y - Theme.sm)
        background: TipSurface {}
        function toggled(chosen, value, on) { const next = chosen.filter(v => v !== value); return on ? next.concat([value]) : next }
        contentItem: AtlasScrollView {
            id: filterScroll
            ColumnLayout {
                width: filterScroll.availableWidth
                spacing: 2
                Label { visible: statusRows.count > 1; text: I18n.t("comments.byStatus"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    id: statusRows
                    model: panel.comments.allStatuses
                    delegate: AtlasCheckBox {
                        required property string modelData
                        visible: statusRows.count > 1 || checked
                        text: I18n.t("comment.status." + modelData)
                        checked: panel.comments.statuses.indexOf(modelData) >= 0
                        onToggled: panel.comments.statuses = filterPopup.toggled(panel.comments.statuses, modelData, checked)
                    }
                }
                Label { Layout.topMargin: statusRows.count > 1 ? Theme.sm : 0; visible: checkRows.count > 1; text: I18n.t("comments.byCheck"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    id: checkRows
                    model: panel.comments.allChecks
                    delegate: AtlasCheckBox {
                        required property string modelData
                        visible: checkRows.count > 1 || checked
                        text: I18n.t("comments.checked." + modelData)
                        checked: panel.comments.checks.indexOf(modelData) >= 0
                        onToggled: panel.comments.checks = filterPopup.toggled(panel.comments.checks, modelData, checked)
                    }
                }
                Label { Layout.topMargin: Theme.sm; visible: wordRows.count > 1; text: I18n.t("comments.filterWords"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    id: wordRows
                    model: panel.comments.allWords
                    delegate: AtlasCheckBox {
                        required property string modelData
                        visible: wordRows.count > 1 || checked
                        text: I18n.t("comments.words." + modelData)
                        checked: panel.comments.words.indexOf(modelData) >= 0
                        onToggled: panel.comments.words = filterPopup.toggled(panel.comments.words, modelData, checked)
                    }
                }
                Label { Layout.topMargin: Theme.sm; text: I18n.t("comments.byDate"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                ButtonGroup { id: dates }
                Repeater {
                    model: [{ days: 0, key: "comments.date.any" }, { days: 1, key: "comments.date.today" },
                            { days: 7, key: "comments.date.week" }, { days: 30, key: "comments.date.month" }]
                    delegate: AtlasRadioButton {
                        required property var modelData
                        ButtonGroup.group: dates
                        text: I18n.t(modelData.key)
                        checked: panel.comments.days === modelData.days
                        onClicked: panel.comments.days = modelData.days
                    }
                }
                Label { Layout.topMargin: Theme.sm; text: I18n.t("comments.filterType"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    model: panel.comments.allKinds
                    delegate: AtlasCheckBox {
                        required property string modelData
                        text: I18n.t(CommentTools.kind(modelData).key)
                        checked: panel.comments.kinds.indexOf(modelData) >= 0
                        onToggled: panel.comments.kinds = filterPopup.toggled(panel.comments.kinds, modelData, checked)
                    }
                }
                Label { Layout.topMargin: Theme.sm; text: I18n.t("comments.filterAuthor"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    model: panel.comments.allAuthors
                    delegate: AtlasCheckBox {
                        required property string modelData
                        text: modelData.length > 0 ? I18n.content(modelData) : I18n.t("comments.noAuthor")
                        checked: panel.comments.authors.indexOf(modelData) >= 0
                        onToggled: panel.comments.authors = filterPopup.toggled(panel.comments.authors, modelData, checked)
                    }
                }
                AtlasCheckBox {
                    text: I18n.t("comments.firstAuthorOnly")
                    checked: panel.comments.firstAuthorOnly
                    onToggled: panel.comments.firstAuthorOnly = checked
                }
                Label { Layout.topMargin: Theme.sm; text: I18n.t("comments.byColor"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                Repeater {
                    model: panel.comments.allColors
                    delegate: RowLayout {
                        id: colorRow
                        required property string modelData
                        spacing: Theme.sm
                        AtlasCheckBox {
                            text: CommentTools.colorName(colorRow.modelData)
                            checked: panel.comments.colors.indexOf(colorRow.modelData) >= 0
                            onToggled: panel.comments.colors = filterPopup.toggled(panel.comments.colors, colorRow.modelData, checked)
                        }
                        Rectangle {
                            implicitWidth: 14; implicitHeight: 14; radius: Theme.radiusSmall
                            color: colorRow.modelData
                            border.width: 1
                            border.color: Theme.controlBorder
                        }
                    }
                }
                AtlasButton {
                    Layout.topMargin: Theme.sm
                    text: I18n.t("comments.clearFilter")
                    enabled: panel.filtered
                    onClicked: panel.clearChoices()
                }
            }
        }
    }
}
