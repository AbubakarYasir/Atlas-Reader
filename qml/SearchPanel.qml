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

    required property var view          // ReaderViewport
    required property var bookmarks    // BookmarkModel
    required property var comments     // CommentsModel
    property bool canMark: false       // the results can be highlighted
    signal markRequested()
    property string documentTitle
    property string sourcePath
    signal toastRequested(string text)
    signal problemReported(string text)
    signal bookmarkChosen(var found)
    signal commentChosen(string id)
    signal bookHitChosen(var hit)      // a result in one of several books

    // The list is one: bookmarks and comments first, then the text down the book.
    readonly property int extras: view.searchExtras.length
    property int extra: -1             // the bookmark or comment last opened from the list
    readonly property int shown: extra >= 0 ? extra : view.searchIndex >= 0 ? view.searchIndex + extras : -1
    readonly property int found: view.searchHits.length + extras
    // Where to look: "book" is this one; else "open", "library" or "folder" (booksSearch).
    readonly property bool several: AppState.searchScope !== "book"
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
        if (AppState.searchScope === "book") {
            view.find(field.text, preferences.searchFlags)
            gather()
        } else if (AppState.searchScope === "open") {
            booksSearch.searchOpenBooks(field.text, preferences.searchFlags)
        } else {
            booksSearch.searchFolders(field.text, preferences.searchFlags, AppState.searchScope === "folder" ? [AppState.searchFolder]
                                                                                                       : libraryController.roots.map(root => root.path))
        }
    }
    onVisibleChanged: {
        if (!visible) return
        if (view.searchQuery !== seenQuery) gather()
        if (several && field.text.length === 0) field.text = booksSearch.query
    }
    function look(scope) {
        if (scope === "choose") { folderDialog.open(); return }
        AppState.searchScope = scope
    }
    function gather() {
        const words = seenQuery = view.searchQuery
        const how = [words, preferences.searchFlags]
        extra = -1
        view.searchExtras = (preferences.searchBookmarks ? bookmarks.searchBookmarks(...how) : [])
            .concat(preferences.searchComments ? comments.searchComments(...how) : [])
    }
    function show(index) {
        if (index < 0) return
        if (several) {
            const line = booksSearch.data(booksSearch.index(index, 0), 256 /* Qt.UserRole */)
            row = index
            if (line.kind === "book") booksSearch.fold(index, !line.folded)
            else bookHitChosen(line)
            return
        }
        if (index >= extras) { extra = -1; view.showSearchHit(index - extras); return }
        const one = view.searchExtras[index]
        extra = index
        if (one.source === "bookmark") bookmarkChosen(one)
        else commentChosen(one.id)
    }

    function lineAt(index) { return several ? booksSearch.data(booksSearch.index(index, 0), 256 /* Qt.UserRole */) : view.searchResults[index] }
    function openMenu(index, item, x, y) {
        const line = index >= 0 ? lineAt(index) : null
        if (!line) return
        resultMenu.index = index
        resultMenu.line = line
        resultMenu.popup(item, x, y)
    }
    AtlasMenu {
        id: resultMenu
        property int index: -1
        property var line: ({})
        readonly property bool book: line.kind === "book"
        AtlasMenuItem { applies: resultMenu.book; iconName: "open"; text: I18n.t("action.open"); onTriggered: readerController.openLocalPath(resultMenu.line.path) }
        AtlasMenuItem { applies: !resultMenu.book; text: I18n.t("find.goToResult"); onTriggered: panel.show(resultMenu.index) }
        AtlasMenuItem {
            applies: !resultMenu.book
            iconName: "copy"
            text: I18n.t("comment.copyText")
            onTriggered: readerController.copyText((resultMenu.line.before + resultMenu.line.match + resultMenu.line.after).trim())
        }
        AtlasMenuItem { applies: panel.several; iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showPathInFolder(resultMenu.line.path) }
    }

    // In a low window the options give way to the results until the reader asks for them.
    property var optionsAsked
    readonly property bool optionsShown: optionsAsked !== undefined ? optionsAsked
        : height >= 640 || (several ? booksSearch.query : view.searchQuery).length === 0

    color: Theme.panel
    Keys.onEscapePressed: closeRequested() // the field clears its text first
    Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: Theme.chromeLine }

    Connections {
        target: panel.view
        function onSearchChanged() {
            if (panel.view.searchIndex !== panel.seenIndex) panel.extra = -1 // F3 went on through the text
            panel.seenIndex = panel.view.searchIndex
            if (panel.visible && panel.view.searchQuery !== panel.seenQuery) panel.gather() // searched from the Find bar
        }
    }
    Connections {
        target: preferences
        // Several books are searched again only when asked to.
        function onSearchOptionsChanged() { if (panel.visible && !panel.several && field.text.trim().length > 0) panel.run() }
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
            placeholderText: I18n.t("find.placeholder")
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
                model: [
                    { value: "book", label: I18n.t("find.thisBook") },
                    { value: "open", label: I18n.t("find.openBooks") },
                    { value: "library", label: I18n.t("find.library") }
                ].concat(AppState.searchFolder.length > 0 ? [{ value: "folder", label: AppState.searchFolder.split(/[\\/]/).filter(p => p.length > 0).pop() }] : [],
                         [{ value: "choose", label: I18n.t("find.chooseFolder") }])
                value: AppState.searchScope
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
                visible: !panel.several
                text: I18n.t("find.bookmarks")
                checked: preferences.searchBookmarks
                onToggled: preferences.searchBookmarks = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                visible: !panel.several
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
                readonly property bool stops: panel.several && booksSearch.running
                kind: stops ? "secondary" : "primary"
                iconName: stops ? "dismiss" : "search"
                text: I18n.t(stops ? "find.stop" : "find.search")
                enabled: stops || field.text.trim().length > 0 && (AppState.searchScope !== "library" || libraryController.rootCount > 0)
                onClicked: stops ? booksSearch.stop() : panel.run()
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
            onTextChanged: (text) => { if (visible && !(panel.several ? booksSearch.running : panel.view.searching)) Accessible.announce(text, Accessible.Polite) }
            text: panel.several ? panel.severalStatus()
                : panel.view.searching
                ? I18n.t("find.progress", panel.found, Math.round(panel.view.searchProgress * 100))
                : panel.found === 0 ? I18n.t("find.noResults")
                : I18n.t("find.total", panel.found) + (panel.view.searchFull ? "\n" + I18n.t("find.booksFull") : "")
            color: Theme.muted
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
        }
        AtlasProgressBar {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: panel.several ? booksSearch.running : panel.view.searching
            indeterminate: panel.several && booksSearch.booksTotal === 0
            value: panel.several ? booksSearch.booksDone / Math.max(1, booksSearch.booksTotal) : panel.view.searchProgress
            Accessible.name: I18n.t("find.searching")
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            Layout.bottomMargin: Theme.sm
            spacing: Theme.xs
            readonly property bool done: panel.several ? !booksSearch.running && booksSearch.found > 0 : !panel.view.searching && panel.found > 0
            visible: done
            AtlasButton {
                visible: panel.canMark && !panel.several && panel.view.searchHits.length > 0
                iconName: "highlight"
                text: I18n.t("comments.highlightResults")
                onClicked: panel.markRequested()
            }
            Item { Layout.fillWidth: true }
            AtlasToolButton {
                iconName: "save"
                text: I18n.t("find.saveResults")
                enabled: !panel.saving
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
            model: panel.several ? booksSearch : panel.view.searchResults
            currentIndex: panel.several ? panel.row : panel.shown
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: I18n.t("find.results")
            Keys.onReturnPressed: panel.show(currentIndex)
            Keys.onEnterPressed: panel.show(currentIndex)
            // As in Foxit: Alt+Shift+Left and Right go from book to book.
            Keys.onPressed: (event) => {
                if (AppState.isMenuKey(event) && currentItem) {
                    panel.openMenu(currentIndex, currentItem, currentItem.width / 3, currentItem.height)
                    event.accepted = true
                    return
                }
                if (!panel.several || event.modifiers !== (Qt.AltModifier | Qt.ShiftModifier) || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)) return
                const next = booksSearch.bookFrom(currentIndex, (event.key === Qt.Key_Right) !== I18n.rtl ? 1 : -1)
                if (next >= 0) { panel.row = next; currentIndex = Qt.binding(() => panel.several ? panel.row : panel.shown) }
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
                readonly property bool chosen: index === (panel.several ? panel.row : panel.shown)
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
                    onTapped: (point) => panel.openMenu(hitRow.index, hitRow, point.position.x, point.position.y)
                }
                HoldTap { onHeld: (point) => panel.openMenu(hitRow.index, hitRow, point.x, point.y) }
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
                        : I18n.t("find.pageShort", panel.several ? hitRow.modelData.page + 1 : I18n.isolate(AppState.pageLabel(panel.view, hitRow.modelData.page + 1)))
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
                contentItem: Text {
                    id: hitText
                    // Bold splits a word into separately shaped runs; a zero-width
                    // joiner on both sides keeps Arabic and Urdu letters connected.
                    readonly property string joinBefore: hitRow.modelData.joinsBefore ? "\u200D" : ""
                    readonly property string joinAfter: hitRow.modelData.joinsAfter ? "\u200D" : ""
                    readonly property real textStart: Theme.md + (sourceIcon.visible || panel.several ? sourceIcon.width + Theme.xs : 0)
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

    function severalStatus() {
        const search = booksSearch
        const words = [search.running && search.booksTotal === 0 ? I18n.t("find.readingFolders")
            : search.running ? I18n.t("find.booksProgress", search.found, search.booksDone, search.booksTotal)
            : search.found === 0 ? I18n.t("find.noResults")
            : I18n.t("find.booksTotal", search.found, search.booksFound)]
        if (search.full) words.push(I18n.t("find.booksFull"))
        if (!search.running && search.booksSkipped > 0) words.push(I18n.t("find.booksSkipped", search.booksSkipped))
        return words.join("\n")
    }
    function escapeHtml(s) {
        return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
}
