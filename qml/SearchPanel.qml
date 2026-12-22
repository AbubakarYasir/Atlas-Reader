import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts

// Search panel (Foxit Advanced Search, Ctrl+Shift+F; N4.5): docked on the
// trailing side. Results stream in page by page with their surrounding text;
// Arabic and Urdu matching ignores harakat, tatweel and letter variants.
Rectangle {
    id: panel

    property var results: null         // BookSearch of the book in front; none beside the Library
    readonly property var view: results ? results.view : null
    property bool canMark: false       // the results can be highlighted
    signal markRequested(var leftOut)  // places in view.searchHits
    property string documentTitle
    property string sourcePath
    signal toastRequested(string text)
    signal problemReported(string text)

    readonly property int found: results ? results.found : 0
    readonly property bool searching: view !== null && view.searching
    // Where to look: "book" is this one; else "open", "library" or "folder" (booksSearch).
    readonly property string scope: view || AppState.searchScope !== "book" ? AppState.searchScope : "library"
    readonly property bool several: scope !== "book"
    property int row: -1               // in the results of several books
    property int seenIndex: -1
    property string seenQuery: ""
    signal closeRequested()

    function focusField(text) {
        if (text && text.length > 0) field.text = text
        field.forceActiveFocus()
        field.selectAll()
    }
    function run() {
        if (field.text.trim().length === 0) return
        preferences.addRecentSearch(field.text)
        row = -1
        if (scope === "book") {
            results.find(field.text, preferences.searchFlags)
            seenQuery = view.searchQuery
        } else if (scope === "open") {
            booksSearch.searchOpenBooks(field.text, preferences.searchFlags)
        } else {
            booksSearch.searchFolders(field.text, preferences.searchFlags, scope === "folder" ? [AppState.searchFolder] : libraryController.roots.map(root => root.path))
        }
    }
    function stop() {
        if (several) booksSearch.stop()
        else results.stop()
    }
    function gather() {
        seenQuery = view.searchQuery
        results.gather()
    }
    onVisibleChanged: {
        if (!visible) return
        if (view && view.searchQuery !== seenQuery) gather()
        if (several && field.text.length === 0) field.text = booksSearch.query
    }
    function look(scope) {
        if (scope === "choose") { folderDialog.open(); return }
        AppState.searchScope = scope
    }
    function show(index) {
        if (index < 0) return
        if (several) {
            const line = booksSearch.data(booksSearch.index(index, 0), 256 /* Qt.UserRole */)
            row = index
            if (line.kind === "book") booksSearch.fold(index, !line.folded)
            else {
                if (!view) { // from the Library: the results come along beside the book
                    AppState.searchScope = scope
                    preferences.rightPanel = "search"
                }
                AppState.bookHit = null
                readerController.openLocalPathAt(line.path, -1)
                AppState.bookHit = Object.assign({ query: booksSearch.query, flags: booksSearch.flags }, line)
            }
            return
        }
        results.show(index)
    }
    // A result as it reads in the book, with where it stands if asked.
    function copyResult(hit, withPage) {
        const words = (hit.before + hit.match + hit.after).trim()
        const title = several ? hit.path.split(/[\\/]/).pop().replace(/\.pdf$/i, "") : documentTitle
        const page = hit.page < 0 ? "" : ", " + I18n.t("find.pageShort", pageName(hit))
        booksSearch.copy(several ? hit.path : sourcePath, withPage ? words + " (" + title + page + ")" : words)
    }
    function pageName(hit) {
        return several ? preferences.printedNumbers && hit.label || String(hit.page + 1) : AppState.pageLabel(view, hit.page + 1)
    }

    // ---- choosing which results are highlighted
    property bool ticking: false
    property var leftOut: []           // places in view.searchHits
    readonly property int ticked: view ? view.searchHits.length - leftOut.length : 0
    readonly property int allTicks: leftOut.length === 0 ? Qt.Checked : ticked === 0 ? Qt.Unchecked : Qt.PartiallyChecked
    function tick(place) {
        leftOut = leftOut.indexOf(place) >= 0 ? leftOut.filter(other => other !== place) : leftOut.concat([place])
    }
    onSeveralChanged: ticking = false
    onSearchingChanged: { ticking = false; leftOut = [] }

    // In a low window the options give way to the results until the reader asks for them.
    property var optionsAsked
    readonly property bool optionsShown: optionsAsked !== undefined ? optionsAsked
        : height >= 640 || (several ? booksSearch.query : view ? view.searchQuery : "").length === 0

    color: Theme.panel
    Keys.onEscapePressed: closeRequested() // the field clears its text first
    Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: Theme.chromeLine }

    Connections {
        target: panel.view
        function onSearchChanged() {
            if (panel.view.searchIndex !== panel.seenIndex) panel.results.extra = -1 // F3 went on through the text
            panel.seenIndex = panel.view.searchIndex
            if (panel.visible && panel.view.searchQuery !== panel.seenQuery) panel.gather() // searched from the Find bar
        }
    }
    Connections {
        target: preferences
        // Several books are searched again only when asked to.
        function onSearchOptionsChanged() { if (panel.visible && !panel.several && field.text.trim().length > 0) panel.run() }
    }
    // Books come in above the chosen one, or are folded there: it stays the chosen one.
    Connections {
        target: booksSearch
        function onRowsInserted(parent, first, last) { if (panel.row >= first) panel.row += last - first + 1 }
        function onRowsRemoved(parent, first, last) { if (panel.row > last) panel.row -= last - first + 1 }
        function onModelReset() { panel.row = -1 }
        function onCopyRefused() { if (panel.visible) panel.problemReported(I18n.t("toast.copyNotAllowed")) }
    }
    // The results as a table or a list of quotations.
    property bool saving: false
    function saveResults(file) {
        saving = true
        const hits = several ? [] : view.searchResults.map(hit => Object.assign({}, hit, { label: hit.page >= 0 ? AppState.pageLabel(view, hit.page + 1) : "" }))
        booksSearch.save(file, several ? {} : { title: documentTitle, path: sourcePath, hits: hits }, {
            title: I18n.t("find.resultsFor", several ? booksSearch.query : view.searchQuery), book: I18n.t("find.book"), page: I18n.t("comment.page"),
            found: I18n.t("find.foundText"), text: I18n.t("find.context"), pageHeading: I18n.t("comments.page", "%1")
        })
    }
    Connections {
        target: booksSearch
        enabled: panel.saving
        function onResultsSaved(error, target, withoutText) {
            panel.saving = false
            if (error.length > 0) panel.problemReported(I18n.t("comments.exportError." + error))
            else panel.toastRequested(I18n.t("exchange.exported", I18n.isolate(target.split(/[\\/]/).pop()))
                                      + (withoutText > 0 ? "\n" + I18n.t("find.withoutText", withoutText) : ""))
        }
    }
    FileDialog {
        id: resultsDialog
        title: I18n.t("find.saveResults").replace("…", "")
        fileMode: FileDialog.SaveFile
        nameFilters: [I18n.t("comments.filterCsv") + " (*.csv)", I18n.t("exchange.filterMarkdown") + " (*.md)"]
        defaultSuffix: "csv"
        onAccepted: panel.saveResults(selectedFile)
    }
    FolderDialog {
        id: folderDialog
        title: I18n.t("dialog.chooseFolder")
        onAccepted: {
            AppState.searchFolder = readerController.localPath(selectedFolder)
            AppState.searchScope = "folder"
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.xs
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("panel.search")
                color: Theme.ink
                font.pixelSize: Theme.fontBody
            }
            AtlasToolButton {
                iconName: "dismiss"
                text: I18n.t("action.close")
                onClicked: panel.closeRequested()
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        AtlasSearchField {
            id: field
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            placeholderText: I18n.t(panel.several ? "library.searchInside" : "find.placeholder")
            selectByMouse: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("panel.search")
            earlier: preferences.recentSearches
            onEarlierChosen: panel.run()
            onAccepted: panel.run()
            onCleared: panel.several ? booksSearch.searchFolders("", 0, []) : panel.view.clearSearch()
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.xs
            spacing: Theme.xs
            AtlasComboBox {
                Layout.fillWidth: true
                name: I18n.t("find.lookIn")
                opensByKey: true
                model: (panel.view ? [{ value: "book", label: I18n.t("find.thisBook") }] : []).concat([
                    { value: "open", label: I18n.t("find.openBooks") },
                    { value: "library", label: I18n.t("find.library") }
                ], AppState.searchFolder.length > 0 ? [{ value: "folder", label: AppState.searchFolder.split(/[\\/]/).filter(p => p.length > 0).pop() }] : [],
                         [{ value: "choose", label: I18n.t("find.chooseFolder") }])
                value: panel.scope
                onChosen: (scope) => { panel.look(scope); currentIndex = Qt.binding(() => model.findIndex(row => row.value === value)) }
            }
            AtlasComboBox {
                Layout.fillWidth: true
                name: I18n.t("find.match")
                model: [{ value: 0, label: I18n.t("find.phrase") }, { value: 1, label: I18n.t("find.allWords") }, { value: 3, label: I18n.t("find.nearWords") }, { value: 2, label: I18n.t("find.anyWord") }]
                value: preferences.searchMatch
                onChosen: (match) => preferences.searchMatch = match
            }
        }
        ColumnLayout {
            visible: panel.optionsShown
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            spacing: 0
            AtlasCheckBox {
                text: I18n.t("find.wholeWords")
                checked: preferences.searchWholeWords
                onToggled: preferences.searchWholeWords = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.matchCase")
                checked: preferences.searchMatchCase
                onToggled: preferences.searchMatchCase = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.diacritics")
                checked: preferences.searchDiacritics
                onToggled: preferences.searchDiacritics = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.pageText")
                checked: preferences.searchText
                onToggled: preferences.searchText = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.bookmarks")
                checked: preferences.searchBookmarks
                onToggled: preferences.searchBookmarks = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.comments")
                checked: preferences.searchComments
                onToggled: preferences.searchComments = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            AtlasToolButton {
                iconName: "options"
                text: I18n.t("find.options")
                choice: true
                on: panel.optionsShown
                onClicked: panel.optionsAsked = !panel.optionsShown
            }
            Item { Layout.fillWidth: true }
            AtlasButton {
                readonly property bool stops: panel.several ? booksSearch.running : panel.searching
                kind: stops ? "secondary" : "primary"
                iconName: stops ? "dismiss" : "search"
                text: I18n.t(stops ? "find.stop" : "find.search")
                enabled: stops || field.text.trim().length > 0 && (preferences.searchText || preferences.searchBookmarks || preferences.searchComments)
                    && (panel.scope !== "library" || libraryController.rootCount > 0)
                onClicked: stops ? panel.stop() : panel.run()
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: !panel.several && !panel.view.hasText && panel.view.textReady
            text: I18n.t("find.noText")
            color: Theme.warning
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            Layout.bottomMargin: Theme.xs
            visible: panel.several ? booksSearch.query.length > 0 : panel.view.searchQuery.length > 0
            onTextChanged: (text) => { if (visible && !(panel.several ? booksSearch.running : panel.searching)) Accessible.announce(text, Accessible.Polite) }
            text: panel.several ? panel.severalStatus()
                : panel.view.searching
                ? I18n.t("find.progress", panel.found, Math.round(panel.view.searchProgress * 100))
                : panel.found === 0 ? I18n.t("find.noResults")
                : I18n.t("find.total", panel.found) + (panel.view.searchFull ? "\n" + I18n.t("find.booksFull") : panel.results.stopped ? "\n" + I18n.t("find.stopped") : "")
            color: Theme.muted
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
        }
        AtlasProgressBar {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: panel.several ? booksSearch.running : panel.searching
            indeterminate: panel.several && booksSearch.booksTotal === 0
            value: panel.several ? booksSearch.booksDone / Math.max(1, booksSearch.booksTotal) : panel.view.searchProgress
            Accessible.name: I18n.t("find.searching")
        }
        AtlasButton {
            Layout.leftMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            visible: panel.several && !booksSearch.running && booksSearch.skipped.length > 0
            iconName: "info"
            text: I18n.t("find.booksSkipped", booksSearch.skipped.length)
            onClicked: skippedBooks.open()
        }
        AtlasCheckBox {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: panel.ticking
            text: I18n.t("find.tickAll")
            checkState: panel.allTicks
            nextCheckState: () => panel.leftOut.length === 0 ? Qt.Unchecked : Qt.Checked
            onToggled: {
                panel.leftOut = panel.leftOut.length === 0 ? panel.view.searchHits.map((hit, place) => place) : []
                checkState = Qt.binding(() => panel.allTicks)
            }
        }
        RowLayout {
            Layout.margins: Theme.sm
            Layout.topMargin: Theme.xs
            visible: panel.ticking
            spacing: Theme.sm
            AtlasButton {
                kind: "primary"
                iconName: "highlight"
                text: I18n.t("find.highlightTicked", panel.ticked)
                enabled: panel.ticked > 0
                onClicked: { panel.markRequested(panel.leftOut); panel.ticking = false }
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: panel.ticking = false }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            spacing: Theme.xs
            readonly property bool done: panel.several ? booksSearch.found > 0 : !panel.searching && panel.found > 0
            visible: done && !panel.ticking
            AtlasButton {
                visible: panel.canMark && !panel.several && panel.view.searchHits.length > 0
                iconName: "highlight"
                text: I18n.t("comments.highlightResults")
                onClicked: { panel.leftOut = []; panel.ticking = true }
            }
            Item { Layout.fillWidth: true }
            AtlasToolButton {
                id: sortButton
                visible: panel.several
                iconName: "arrow_sort"
                text: I18n.t("find.sort")
                onClicked: sortMenu.popup(sortButton, 0, sortButton.height)
                AtlasMenu {
                    id: sortMenu
                    Repeater {
                        model: ["find.sort.found", "find.sort.name", "find.sort.date", "find.sort.count"]
                        delegate: AtlasMenuItem {
                            required property int index
                            required property string modelData
                            text: I18n.t(modelData)
                            choice: true
                            on: booksSearch.order === index
                            onTriggered: booksSearch.order = index
                        }
                    }
                }
            }
            AtlasToolButton {
                iconName: "save"
                text: I18n.t("find.saveResults")
                enabled: !panel.saving && !(panel.several && booksSearch.running)
                onClicked: resultsDialog.open()
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            model: panel.several ? booksSearch : panel.view ? panel.view.searchResults : []
            currentIndex: panel.several ? panel.row : panel.results ? panel.results.shown : -1
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: I18n.t("find.results")
            Keys.onReturnPressed: panel.show(currentIndex)
            Keys.onEnterPressed: panel.show(currentIndex)
            function goTo(index) {
                currentIndex = Math.max(0, Math.min(count - 1, index))
            }
            Keys.onPressed: (event) => {
                const screen = Math.max(1, Math.floor(height / 40))
                const to = { [Qt.Key_Home]: 0, [Qt.Key_End]: count - 1, [Qt.Key_PageUp]: currentIndex - screen, [Qt.Key_PageDown]: currentIndex + screen }[event.key]
                if (event.modifiers === Qt.NoModifier && to !== undefined && count > 0) {
                    goTo(to)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Space && panel.ticking && currentItem && currentItem.place >= 0) {
                    panel.tick(currentItem.place)
                    event.accepted = true
                    return
                }
                if (AppState.isMenuKey(event)) {
                    if (currentItem) resultMenu.openFor(currentItem, Theme.md, currentItem.height)
                    event.accepted = true
                    return
                }
                // As in Foxit: Alt+Shift+Left and Right go from book to book.
                if (!panel.several || event.modifiers !== (Qt.AltModifier | Qt.ShiftModifier) || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)) return
                const next = booksSearch.bookFrom(currentIndex, (event.key === Qt.Key_Right) !== I18n.rtl ? 1 : -1)
                if (next >= 0) { panel.row = next; currentIndex = Qt.binding(() => panel.several ? panel.row : panel.results ? panel.results.shown : -1) }
                event.accepted = true
            }

            delegate: AbstractButton {
                id: hitRow
                required property int index
                required property var modelData
                width: ListView.view.width
                implicitHeight: hitText.implicitHeight + 10
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                Accessible.role: Accessible.ListItem
                readonly property string source: modelData.source || "" // "" is the text of the page
                readonly property bool book: modelData.kind === "book"
                readonly property bool chosen: index === (panel.several ? panel.row : panel.results.shown)
                readonly property int place: panel.several || source.length > 0 ? -1 : index - panel.results.extras // in view.searchHits
                readonly property bool tickable: panel.ticking && place >= 0
                readonly property bool isTicked: tickable && panel.leftOut.indexOf(place) < 0
                Accessible.checkable: tickable
                Accessible.checked: isTicked
                Accessible.name: book ? modelData.title + ", " + I18n.t("find.total", modelData.count)
                    : (source.length > 0 ? sourceIcon.where + ", " : "") + modelData.before + modelData.match + modelData.after + (pageNumber.text.length > 0 ? ", " + pageNumber.text : "")
                Accessible.selected: chosen
                property bool a11yTreeRow: book // reported as open or folded
                readonly property bool hasChildren: book
                readonly property bool expanded: book && !modelData.folded
                onExpandedChanged: atlasAccessibility.expandedChanged(hitRow)
                function a11yToggle() { panel.show(index) }
                ToolTip.visible: book && hovered
                ToolTip.delay: Theme.tipDelay
                ToolTip.text: book ? I18n.path(modelData.path) : ""
                onClicked: panel.show(index)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => resultMenu.openFor(hitRow, point.position.x, point.position.y)
                }
                HoldTap { onHeld: (point) => resultMenu.openFor(hitRow, point.x, point.y) }
                AtlasCheckBox {
                    id: tickBox
                    visible: hitRow.tickable
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.md
                    anchors.top: parent.top
                    anchors.topMargin: 1
                    z: 1
                    focusPolicy: Qt.NoFocus
                    Accessible.ignored: true
                    checked: hitRow.isTicked
                    onToggled: { panel.tick(hitRow.place); checked = Qt.binding(() => hitRow.isTicked) }
                }
                IconImage {
                    id: sourceIcon
                    readonly property string where: hitRow.source === "bookmark" ? I18n.t("find.inBookmark") : I18n.t("find.inComment")
                    visible: hitRow.source.length > 0 || hitRow.book
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.md
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    width: 16
                    height: 16
                    sourceSize: Qt.size(16, 16)
                    source: Theme.icon(hitRow.book ? (hitRow.modelData.folded ? (I18n.rtl ? "chevron_left" : "chevron_right") : "chevron_down")
                                                   : hitRow.source === "bookmark" ? "bookmark" : "note")
                    color: Theme.ink
                }
                background: Rectangle {
                    color: hitRow.chosen ? Theme.selectedRow : hitRow.down ? Theme.pressed : hitRow.hovered ? Theme.hover : "transparent"
                    // Where the arrow keys are; Enter goes there.
                    readonly property bool ringed: list.activeFocus && hitRow.ListView.isCurrentItem && atlasAccessibility.keyboardInUse
                    border.width: Theme.markWidth(ringed, hitRow.chosen, hitRow.hovered)
                    border.color: Theme.markColor(ringed)
                }
                Text {
                    id: pageNumber
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.scrollBar + 2
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    text: hitRow.book ? hitRow.modelData.count : hitRow.modelData.page < 0 ? ""
                        : I18n.t("find.pageShort", I18n.isolate(panel.pageName(hitRow.modelData)))
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
                contentItem: Text {
                    id: hitText
                    // Bold splits a word into separately shaped runs; a zero-width
                    // joiner on both sides keeps Arabic and Urdu letters connected.
                    readonly property string joinBefore: hitRow.modelData.joinsBefore ? "\u200D" : ""
                    readonly property string joinAfter: hitRow.modelData.joinsAfter ? "\u200D" : ""
                    readonly property real textStart: Theme.md + (sourceIcon.visible || panel.several || hitRow.tickable ? sourceIcon.width + Theme.xs : 0)
                    // the page number sits on the trailing side in either direction
                    leftPadding: hitRow.mirrored ? pageNumber.implicitWidth + Theme.scrollBar + Theme.sm : textStart
                    rightPadding: hitRow.mirrored ? textStart : pageNumber.implicitWidth + Theme.scrollBar + Theme.sm
                    topPadding: 5
                    bottomPadding: 5
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: Theme.ink
                    font.family: I18n.contentFamily(hitRow.book ? hitRow.modelData.title : hitRow.modelData.match)
                    font.pixelSize: Theme.fontCaption
                    text: hitRow.book ? "<b>" + panel.escapeHtml(hitRow.modelData.title) + "</b>"
                        : panel.escapeHtml(hitRow.modelData.before) + joinBefore + "<b>" + joinBefore
                        + panel.escapeHtml(hitRow.modelData.match) + joinAfter + "</b>" + joinAfter
                        + panel.escapeHtml(hitRow.modelData.after)
                }
            }
        }
    }

    MessageWindow {
        id: skippedBooks
        title: I18n.t("find.skippedTitle")
        text: I18n.t("find.skippedText")
        onOpened: closeSkipped.forceActiveFocus(Qt.TabFocusReason)
        extra: [AtlasScrollView {
            id: skippedScroll
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(skippedNames.implicitHeight, 240)
            ColumnLayout {
                id: skippedNames
                width: skippedScroll.availableWidth
                spacing: Theme.sm
                Repeater {
                    model: skippedBooks.visible ? booksSearch.skipped : []
                    delegate: ColumnLayout {
                        id: skippedBook
                        required property var modelData
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            font.family: I18n.contentFamily(text)
                            color: Theme.ink
                            text: I18n.isolate(skippedBook.modelData.title)
                            HoverHandler { id: overName }
                            ToolTip.visible: overName.hovered
                            ToolTip.delay: Theme.tipDelay
                            ToolTip.text: I18n.path(skippedBook.modelData.path)
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            wrapMode: Text.WordWrap
                            color: Theme.muted
                            font.pixelSize: Theme.fontCaption
                            text: I18n.t("find.skipped." + skippedBook.modelData.reason)
                        }
                    }
                }
            }
        }]
        AtlasButton { id: closeSkipped; kind: "primary"; text: I18n.t("action.close"); onClicked: skippedBooks.close() }
    }

    AtlasMenu {
        id: resultMenu
        property int index: -1
        property var line: ({})
        readonly property bool book: line.kind === "book"
        function openFor(item, x, y) {
            index = item.index
            line = item.modelData
            popup(item, x, y)
        }
        AtlasMenuItem {
            text: resultMenu.book ? I18n.t(resultMenu.line.folded ? "find.unfold" : "find.fold") : I18n.t("find.open")
            onTriggered: panel.show(resultMenu.index)
        }
        AtlasMenuItem { applies: panel.several; iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showPathInFolder(resultMenu.line.path) }
        AtlasMenuSeparator {}
        AtlasMenuItem { applies: !resultMenu.book; iconName: "copy"; text: I18n.t("action.copy"); onTriggered: panel.copyResult(resultMenu.line, false) }
        AtlasMenuItem { applies: !resultMenu.book; text: I18n.t("find.copyWithPage"); onTriggered: panel.copyResult(resultMenu.line, true) }
        AtlasMenuSeparator {}
        AtlasMenuItem { iconName: "save"; text: I18n.t("find.saveResults"); enabled: !panel.saving; onTriggered: resultsDialog.open() }
    }

    function severalStatus() {
        const search = booksSearch
        const words = [search.running && search.booksTotal === 0 ? I18n.t("find.readingFolders")
            : search.running ? I18n.t("find.booksProgress", search.found, search.booksDone, search.booksTotal)
            : search.found === 0 ? I18n.t("find.noResults")
            : I18n.t("find.booksTotal", search.found, search.booksFound)]
        if (search.full) words.push(I18n.t("find.booksFull"))
        else if (!search.running && search.booksDone < search.booksTotal) words.push(I18n.t("find.stopped"))
        return words.join("\n")
    }
    function escapeHtml(s) {
        return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
}
