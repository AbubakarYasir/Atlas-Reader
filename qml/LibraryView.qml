import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Dialogs

// Library: folders, favourites, recents and search (N3 behaviour, N4.3 design).
Item {
    id: library

    signal addFolderRequested()
    function askRemoveFolder(folder) {
        removeFolderDialog.folder = folder
        removeFolderDialog.open()
    }
    RemoveFolderDialog { id: removeFolderDialog }
    // Visual QA (--show library-folder-menu, library-folder-remove)
    function foldersQa(ask) {
        if (ask) askRemoveFolder(libraryController.roots[0])
        else folderMenu.openFor(folderList.itemAtIndex(0))
    }
    readonly property bool gridMode: preferences.libraryCards
    property int timesShown: 0   // how far each book was read is looked up again
    FolderDialog {
        id: locateDialog
        property string rootId: ""
        title: I18n.t("library.locateFolder").replace("…", "")
        onAccepted: libraryController.locateRoot(rootId, selectedFolder)
    }
    property alias searchField: searchField

    // Keyboard and screen-reader focus starts in the library: the first book
    // when there are books, otherwise the search field. Without this nothing
    // was focused, so Narrator announced nothing and arrow keys did nothing.
    // The parts F6 goes through.
    function parts() { return [sidebar, bookView] }
    function focusDefault() {
        if (!visible) return
        if (bookView.count > 0) {
            if (bookView.currentIndex < 0) bookView.currentIndex = 0
            bookView.forceActiveFocus(Qt.OtherFocusReason)
        } else {
            searchField.forceActiveFocus(Qt.OtherFocusReason)
        }
    }
    onVisibleChanged: if (visible) { ++timesShown; Qt.callLater(focusDefault) }
    Component.onCompleted: if (visible) Qt.callLater(focusDefault)

    // Book names can use any supported script regardless of interface language.
    // Reserve both title lines and metadata from actual font metrics, not a
    // fixed card height that lets the layout push actions outside the border.
    FontMetrics { id: latinTitleMetrics; font.family: I18n.systemFamily; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold }
    FontMetrics { id: arabicTitleMetrics; font.family: library.gridMode ? I18n.arabicFamily : I18n.systemFamily; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold }
    FontMetrics { id: urduTitleMetrics; font.family: library.gridMode ? I18n.urduFamily : I18n.systemFamily; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold }
    FontMetrics { id: latinDetailMetrics; font.family: I18n.systemFamily; font.pixelSize: Theme.fontCaption }
    FontMetrics { id: arabicDetailMetrics; font.family: library.gridMode ? I18n.arabicFamily : I18n.systemFamily; font.pixelSize: Theme.fontCaption }
    FontMetrics { id: urduDetailMetrics; font.family: library.gridMode ? I18n.urduFamily : I18n.systemFamily; font.pixelSize: Theme.fontCaption }
    readonly property real gridTitleLineHeight: Math.ceil(Math.max(latinTitleMetrics.height, arabicTitleMetrics.height, urduTitleMetrics.height))
    readonly property real gridDetailHeight: Math.ceil(Math.max(latinDetailMetrics.height, arabicDetailMetrics.height, urduDetailMetrics.height))
    readonly property real gridCardHeight: Theme.libraryCoverHeight + 2 * gridTitleLineHeight
        + gridDetailHeight + Theme.controlHeight + 4 * Theme.sm + 2 * Theme.md + 2 * Theme.xs

    function statusText(value) {
        if (value === "scanning") return I18n.t("library.status.scanning")
        if (value === "complete") return I18n.t("library.status.complete", libraryController.lastAddedCount)
        if (value === "completeWithErrors") return I18n.t("library.status.completeWithErrors")
        if (value === "stopped") return I18n.t("library.status.stopped")
        if (value === "noRoots") return I18n.t("library.status.noRoots")
        if (value === "error") return I18n.t("library.status.error")
        return I18n.t("library.status.ready")
    }

    // Why a book cannot be opened, in words and with a picture: never by colour alone.
    component Badge: Rectangle {
        property string state: ""
        visible: state !== "available"
        radius: Theme.radiusSmall
        color: Theme.warningSoft
        border.width: Theme.highContrast ? 1 : 0
        border.color: Theme.line
        implicitWidth: badgeRow.implicitWidth + Theme.md
        implicitHeight: badgeRow.implicitHeight + Theme.xs
        Row {
            id: badgeRow
            anchors.centerIn: parent
            spacing: Theme.xs
            IconImage {
                anchors.verticalCenter: parent.verticalCenter
                source: Theme.icon(parent.parent.state === "locked" ? "lock_closed" : parent.parent.state === "readOnly" || parent.parent.state === "cloud" ? "info" : "warning")
                sourceSize.width: 14
                sourceSize.height: 14
                color: Theme.warning
            }
            Label {
                text: library.availabilityText(parent.parent.state)
                color: Theme.warning
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
            }
        }
    }
    function availabilityText(value) {
        const known = ["available", "locked", "offline", "missing", "unreadable", "unsupported", "readOnly", "cloud"]
        return I18n.t("availability." + (known.indexOf(value) >= 0 ? value : "unavailable"))
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- sidebar
        Rectangle {
            id: sidebar
            Layout.preferredWidth: library.width < 900 ? 200 : 240
            Layout.fillHeight: true
            color: Theme.panel
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.md
                spacing: Theme.xs

                Label {
                    text: I18n.t("library.section.library")
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.DemiBold
                    Layout.leftMargin: Theme.sm
                    Layout.bottomMargin: Theme.xs
                }
                SidebarItem {
                    iconName: "library"
                    text: I18n.t("library.allBooks")
                    selected: libraryController.viewMode === 0 && libraryController.selectedRootId === ""
                    onClicked: { libraryController.selectedRootId = ""; libraryController.viewMode = 0 }
                }
                SidebarItem {
                    iconName: "star"
                    text: I18n.t("library.favorites")
                    selected: libraryController.viewMode === 1
                    onClicked: libraryController.viewMode = 1
                }
                SidebarItem {
                    iconName: "history"
                    text: I18n.t("library.recent")
                    selected: libraryController.viewMode === 2
                    onClicked: libraryController.viewMode = 2
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line; Layout.topMargin: Theme.sm; Layout.bottomMargin: Theme.sm }
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignLeft
                        text: I18n.t("library.section.folders")
                        color: Theme.muted
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                        Layout.leftMargin: Theme.sm
                    }
                    AtlasIconButton {
                        iconName: "folder_add"
                        text: I18n.t("library.addFolder")
                        shortcutHint: "Ctrl+Shift+O"
                        onClicked: library.addFolderRequested()
                    }
                }
                ListView {
                    id: folderList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: Theme.xs
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentHeight > height
                    ScrollBar.vertical: AtlasScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: I18n.t("library.section.folders")
                    model: libraryController.roots
                    delegate: SidebarItem {
                        required property var modelData
                        width: ListView.view.width
                        onActiveFocusChanged: if (activeFocus) ListView.view.positionViewAtIndex(index, ListView.Contain)
                        required property int index
                        iconName: modelData.availability === "available" ? "folder_open" : "warning"
                        text: modelData.name
                        detail: modelData.availability === "available" ? "" : I18n.t("library.folderOffline")
                        selected: libraryController.selectedRootId === modelData.id
                        Accessible.description: modelData.path
                        ToolTip.visible: hovered && !folderMenu.visible
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: I18n.ltr(modelData.path)
                        onClicked: libraryController.selectedRootId = modelData.id
                        Keys.onDeletePressed: library.askRemoveFolder(modelData)
                        Keys.onMenuPressed: folderMenu.openFor(this)
                        Keys.onPressed: (event) => {
                            if (event.key !== Qt.Key_F10 || !(event.modifiers & Qt.ShiftModifier)) return
                            folderMenu.openFor(this)
                            event.accepted = true
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => folderMenu.openFor(parent, point.position)
                        }
                        HoldTap { onHeld: (point) => folderMenu.openFor(parent, point) }
                    }
                    AtlasMenu {
                        id: folderMenu
                        property var folder: null
                        function openFor(row, point) {
                            folder = row.modelData
                            popup(row, point ? point.x : Theme.sm, point ? point.y : row.height)
                        }
                        AtlasMenuItem { iconName: "folder_open"; text: I18n.t("library.openFolder"); onTriggered: readerController.showPathInFolder(folderMenu.folder.path) }
                        AtlasMenuItem { iconName: "copy"; text: I18n.t("tab.copyPath"); onTriggered: readerController.copyText(folderMenu.folder.path) }
                        AtlasMenuItem {
                            text: I18n.t("library.locateFolder")
                            onTriggered: { locateDialog.rootId = folderMenu.folder.id; locateDialog.open() }
                        }
                        AtlasMenuSeparator {}
                        AtlasMenuItem {
                            iconName: "delete"
                            text: I18n.t("library.removeFolder") + "\tDel"
                            onTriggered: library.askRemoveFolder(folderMenu.folder)
                        }
                    }
                }
                AtlasButton {
                    Layout.fillWidth: true
                    visible: libraryController.pendingCount > 0
                    iconName: "warning"
                    text: I18n.t("library.reviewChanges", libraryController.pendingCount)
                    onClicked: reviewPopup.open()
                }
                Label {
                    Layout.fillWidth: true
                    text: I18n.ltr(atlasVersion)
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }

        // ---- main
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: Theme.xl
            spacing: Theme.lg

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignLeft
                        text: libraryController.viewMode === 1 ? I18n.t("library.favorites")
                            : libraryController.viewMode === 2 ? I18n.t("library.recent")
                            : libraryController.selectedRootName !== "" ? libraryController.selectedRootName
                            : I18n.t("library.title")
                        color: Theme.ink
                        font.family: I18n.uiFamily
                        font.pixelSize: Theme.fontDisplay
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                }
                AtlasButton {
                    iconName: "arrow_sync"
                    text: I18n.t("library.rescan")
                    enabled: !libraryController.scanning && libraryController.rootCount > 0
                    Accessible.description: "F5"
                    onClicked: libraryController.rescan()
                }
                AtlasButton {
                    kind: libraryController.rootCount > 0 ? "primary" : "secondary" // the empty Library has its own
                    iconName: "folder_add"
                    text: I18n.t("library.addFolder")
                    Accessible.description: "Ctrl+Shift+O"
                    onClicked: library.addFolderRequested()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                AtlasSearchField {
                    id: searchField
                    Layout.fillWidth: true
                    placeholderText: I18n.t("library.searchPlaceholder")
                    Accessible.name: I18n.t("library.search")
                    selectByMouse: true
                    onTextEdited: searchDelay.restart()
                    onCleared: libraryController.query = ""
                    Timer { id: searchDelay; interval: 180; onTriggered: { libraryController.query = searchField.text; tellCount.restart() } }
                    Timer { // for screen readers, once typing stopped
                        id: tellCount
                        interval: 900
                        onTriggered: if (searchField.activeFocus && searchField.text.length > 0)
                            searchField.Accessible.announce(bookView.count === 0 ? I18n.t("library.empty.noMatch") : I18n.t("library.found", bookView.count), Accessible.Polite)
                    }
                }
                AtlasIconButton {
                    iconName: "list"
                    text: I18n.t("library.listView")
                    choice: true
                    on: !library.gridMode
                    onClicked: preferences.libraryCards = false
                }
                AtlasIconButton {
                    iconName: "grid"
                    text: I18n.t("library.gridView")
                    choice: true
                    on: library.gridMode
                    onClicked: preferences.libraryCards = true
                }
            }

            Rectangle {
                Layout.fillWidth: true
                visible: libraryController.statusKey !== "ready"
                implicitHeight: Theme.controlHeight + Theme.sm
                radius: Theme.radiusControl
                color: libraryController.statusKey === "error" ? Theme.dangerSoft : Theme.rail
                border.color: libraryController.statusKey === "error" ? Theme.dangerBorder : Qt.alpha(Theme.accent, 0.5)
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.md
                    anchors.rightMargin: Theme.md
                    AtlasSpinner { busy: libraryController.scanning; implicitWidth: 20; implicitHeight: 20 }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignLeft
                        text: library.statusText(libraryController.statusKey)
                        color: libraryController.statusKey === "error" ? Theme.danger : Theme.ink
                        elide: Text.ElideRight
                    }
                    AtlasButton {
                        visible: libraryController.scanning
                        kind: "quiet"
                        text: I18n.t("library.stopScan")
                        onClicked: libraryController.stopScan()
                    }
                    AtlasButton {
                        visible: libraryController.pendingCount > 0
                        kind: "quiet"
                        text: I18n.t("library.review")
                        onClicked: reviewPopup.open()
                    }
                }
            }

            GridView {
                id: bookView
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.rightMargin: -Theme.scrollBar // the scroll bar has the page's margin to itself
                readonly property real rowWidth: width - Theme.scrollBar
                clip: true
                model: libraryController
                cellWidth: library.gridMode ? Math.max(220, rowWidth / Math.max(1, Math.floor(rowWidth / 260))) : rowWidth
                cellHeight: library.gridMode ? library.gridCardHeight : 84 + 2 * Theme.scriptExtra
                keyNavigationEnabled: true
                // Focus ring only once the keyboard is in use (Windows convention);
                // focus itself starts here so Narrator and arrow keys work at once.
                readonly property bool showFocus: activeFocus && atlasAccessibility.keyboardInUse
                activeFocusOnTab: true
                ScrollBar.vertical: AtlasScrollBar {}
                function openMenu(cell, from, x, y) {
                    currentIndex = cell.index
                    bookMenu.book = cell
                    bookMenu.popup(from, x, y)
                }
                Keys.onEnterPressed: if (currentItem && currentItem.canOpen) libraryController.openInReader(currentItem.documentId)
                // The book that was clicked or reached by the arrow keys. Nothing looks chosen before that.
                property bool picked: false
                Keys.onPressed: event => {
                    if (AppState.isMenuKey(event) && currentItem) {
                        openMenu(currentItem, currentItem, currentItem.width / 2, currentItem.height / 2)
                        event.accepted = true
                    } else if ([Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].indexOf(event.key) >= 0) picked = true
                }
                AtlasMenu {
                    id: bookMenu
                    property var book: null
                    AtlasMenuItem {
                        applies: bookMenu.book !== null && bookMenu.book.canOpen
                        iconName: "open"
                        text: I18n.t("action.open") + "\tEnter"
                        onTriggered: libraryController.openInReader(bookMenu.book.documentId)
                    }
                    AtlasMenuItem {
                        iconName: bookMenu.book !== null && bookMenu.book.favorite ? "star_filled" : "star"
                        text: I18n.t(bookMenu.book !== null && bookMenu.book.favorite ? "library.unfavorite" : "library.favorite")
                        onTriggered: libraryController.setFavorite(bookMenu.book.documentId, !bookMenu.book.favorite)
                    }
                    AtlasMenuSeparator {}
                    AtlasMenuItem { iconName: "copy"; text: I18n.t("tab.copyPath"); onTriggered: readerController.copyText(bookMenu.book.sourcePath) }
                    AtlasMenuItem { iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showPathInFolder(bookMenu.book.sourcePath) }
                }

                delegate: Item {
                    id: bookCell
                    required property int index
                    required property string documentId
                    required property string bookTitle
                    required property string bookAuthor
                    required property string sourcePath
                    required property string fileName
                    required property string fileStem
                    required property string fileExtension
                    required property string availability
                    required property bool favorite
                    readonly property bool canOpen: ["available", "readOnly", "locked", "cloud"].indexOf(availability) >= 0 // a locked book asks for its password, one in the cloud is fetched
                    readonly property bool hasDistinctTitle: bookTitle.length > 0
                        && bookTitle.toLowerCase() !== fileStem.toLowerCase()
                        && bookTitle.toLowerCase() !== fileName.toLowerCase()
                    readonly property string displayTitle: fileStem || fileName
                    readonly property string readTo: {
                        const place = library.timesShown >= 0 ? preferences.positionFor(sourcePath) : ({})
                        return place.pages > 0 ? I18n.t("nav.pageOf", I18n.isolate(String(place.page)), I18n.isolate(String(place.pages))) : ""
                    }
                    readonly property string detailLine: [hasDistinctTitle ? bookTitle : "", bookAuthor]
                        .filter(function(part) { return part.length > 0 }).join("  ·  ")
                    width: GridView.view.cellWidth
                    height: GridView.view.cellHeight
                    Accessible.role: Accessible.ListItem
                    Accessible.name: displayTitle
                    Accessible.description: [detailLine, readTo, availability === "available" ? "" : library.availabilityText(availability)].filter(s => s.length > 0).join(", ")

                    Rectangle {
                        id: card
                        anchors.fill: parent
                        anchors.margins: Theme.xs
                        radius: Theme.radiusSurface
                        readonly property bool chosen: bookView.picked && bookCell.GridView.isCurrentItem
                        color: chosen ? Theme.selectedRow : hoverArea.hovered ? Theme.hover : Theme.raised
                        border.color: bookView.showFocus && bookCell.GridView.isCurrentItem ? Theme.focusRing
                            : chosen ? Theme.controlBorder : Theme.line
                        border.width: bookView.showFocus && bookCell.GridView.isCurrentItem || chosen && Theme.highContrast ? 2 : 1
                        Behavior on color { ColorAnimation { duration: Theme.fast } }
                        HoverHandler { id: hoverArea }
                        TapHandler {
                            onTapped: {
                                bookView.currentIndex = bookCell.index
                                bookView.picked = true
                                bookView.forceActiveFocus(Qt.MouseFocusReason)
                            }
                            onDoubleTapped: if (bookCell.canOpen) libraryController.openInReader(bookCell.documentId)
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => bookView.openMenu(bookCell, card, point.position.x, point.position.y)
                        }
                        HoldTap { onHeld: (point) => bookView.openMenu(bookCell, card, point.x, point.y) }

                        // ---- list row: cover · text · actions, vertically centred
                        RowLayout {
                            visible: !library.gridMode
                            anchors.fill: parent
                            anchors.leftMargin: Theme.md
                            anchors.rightMargin: Theme.md
                            spacing: Theme.md

                            Rectangle {
                                Layout.preferredWidth: 42
                                Layout.preferredHeight: 56
                                radius: Theme.radiusSmall
                                color: bookCell.canOpen ? Theme.accentSoft : Theme.warningSoft
                                border.color: Theme.line
                                Label {
                                    anchors.centerIn: parent
                                    text: (bookCell.fileExtension || "FILE").toUpperCase()
                                    color: bookCell.canOpen ? Theme.accent : Theme.warning
                                    font.family: I18n.systemFamily
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.DemiBold
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 0
                                Label {
                                    Layout.fillWidth: true
                                    text: I18n.content(bookCell.displayTitle)
                                    color: Theme.ink
                                    font.family: I18n.contentFamily(text)
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.DemiBold
                                    horizontalAlignment: Text.AlignLeft
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: bookCell.detailLine.length > 0
                                    text: I18n.content(bookCell.detailLine)
                                    color: Theme.muted
                                    font.family: I18n.contentFamily(text)
                                    font.pixelSize: Theme.fontCaption
                                    horizontalAlignment: Text.AlignLeft
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: I18n.ltr(I18n.contentIn(bookCell.sourcePath, I18n.systemFamily))
                                    color: Theme.muted
                                    font.family: I18n.systemFamily
                                    font.pixelSize: Theme.fontCaption
                                    horizontalAlignment: Text.AlignLeft
                                    elide: Text.ElideMiddle
                                }
                            }

                            Badge { state: bookCell.availability }
                            Label {
                                visible: text.length > 0
                                text: bookCell.readTo
                                color: Theme.muted
                                font.family: I18n.uiFamily
                                font.pixelSize: Theme.fontCaption
                            }
                            AtlasIconButton {
                                iconName: bookCell.favorite ? "star_filled" : "star"
                                choice: true
                                on: bookCell.favorite
                                text: bookCell.favorite ? I18n.t("library.unfavorite") : I18n.t("library.favorite")
                                onClicked: libraryController.setFavorite(bookCell.documentId, !bookCell.favorite)
                            }
                            AtlasButton {
                                text: I18n.t("action.open")
                                enabled: bookCell.canOpen
                                Accessible.description: I18n.t("library.openDescription")
                                onClicked: libraryController.openInReader(bookCell.documentId)
                            }
                        }

                        // ---- grid card: cover on top, text, actions
                        ColumnLayout {
                            visible: library.gridMode
                            anchors.fill: parent
                            anchors.margins: Theme.md
                            spacing: Theme.sm

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.libraryCoverHeight
                                Layout.minimumHeight: Theme.libraryCoverHeight
                                Layout.maximumHeight: Theme.libraryCoverHeight
                                radius: Theme.radiusControl
                                color: bookCell.canOpen ? Theme.accentSoft : Theme.warningSoft
                                IconImage {
                                    anchors.centerIn: parent
                                    source: Theme.icon("document")
                                    sourceSize.width: 36
                                    sourceSize.height: 36
                                    color: bookCell.canOpen ? Theme.accent : Theme.warning
                                }
                                Label {
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: Theme.sm
                                    text: (bookCell.fileExtension || "FILE").toUpperCase()
                                    color: bookCell.canOpen ? Theme.accent : Theme.warning
                                    font.family: I18n.systemFamily
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.DemiBold
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: I18n.content(bookCell.displayTitle)
                                color: Theme.ink
                                font.family: I18n.contentFamily(text)
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignLeft
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: bookCell.detailLine.length > 0 ? I18n.content(bookCell.detailLine) : I18n.ltr(I18n.contentIn(bookCell.sourcePath, I18n.systemFamily))
                                color: Theme.muted
                                font.family: bookCell.detailLine.length > 0 ? I18n.contentFamily(text) : I18n.systemFamily
                                font.pixelSize: Theme.fontCaption
                                horizontalAlignment: Text.AlignLeft
                                elide: bookCell.detailLine.length > 0 ? Text.ElideRight : Text.ElideMiddle
                            }
                            Item { Layout.fillHeight: true }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs
                                Badge { state: bookCell.availability }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    elide: Text.ElideRight
                                    text: bookCell.availability === "available" ? bookCell.readTo : ""
                                    color: Theme.muted
                                    font.family: I18n.uiFamily
                                    font.pixelSize: Theme.fontCaption
                                }
                                AtlasIconButton {
                                    iconName: bookCell.favorite ? "star_filled" : "star"
                                    choice: true
                                    on: bookCell.favorite
                                    text: bookCell.favorite ? I18n.t("library.unfavorite") : I18n.t("library.favorite")
                                    onClicked: libraryController.setFavorite(bookCell.documentId, !bookCell.favorite)
                                }
                                AtlasButton {
                                    text: I18n.t("action.open")
                                    enabled: bookCell.canOpen
                                    Accessible.description: I18n.t("library.openDescription")
                                    onClicked: libraryController.openInReader(bookCell.documentId)
                                }
                            }
                        }
                    }
                }

                Keys.onReturnPressed: {
                    const item = bookView.currentItem
                    if (item && item.canOpen) libraryController.openInReader(item.documentId)
                }

                // ---- empty state
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(460, parent.width - 40)
                    visible: bookView.count === 0
                    spacing: Theme.md
                    IconImage {
                        Layout.alignment: Qt.AlignHCenter
                        source: Theme.icon(searchField.text.length > 0 ? "search" : "library")
                        sourceSize.width: 40
                        sourceSize.height: 40
                        color: Theme.muted
                    }
                    Label {
                        Layout.fillWidth: true
                        text: searchField.text.length > 0 ? I18n.t("library.empty.noMatch")
                            : libraryController.rootCount === 0 ? I18n.t("library.empty.noFolders")
                            : I18n.t("library.empty.noBooks")
                        color: Theme.muted
                        font.family: I18n.uiFamily
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                    AtlasButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: libraryController.rootCount === 0 && searchField.text.length === 0
                        kind: "primary"
                        iconName: "folder_add"
                        text: I18n.t("library.addFolder")
                        onClicked: library.addFolderRequested()
                    }
                    AtlasButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: searchField.text.length > 0
                        text: I18n.t("search.clear")
                        onClicked: { searchField.clear(); libraryController.query = ""; searchField.forceActiveFocus() }
                    }
                }
            }
        }
    }

    // ---- review of moves/replacements (N3 identity safety)
    Popup {
        id: reviewPopup
        anchors.centerIn: parent
        width: Math.min(700, library.width - 48)
        height: Math.min(560, library.height - 72)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: TipSurface { radius: Theme.radiusSurface }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.xl
            spacing: Theme.md

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: I18n.t("review.title")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                AtlasIconButton { iconName: "dismiss"; text: I18n.t("action.close"); onClicked: reviewPopup.close() }
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("review.explanation")
                color: Theme.muted
                wrapMode: Text.WordWrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: Theme.sm
                model: libraryController.pendingProposals
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width
                    height: proposalColumn.implicitHeight + Theme.xl
                    radius: Theme.radiusControl
                    color: Theme.raised
                    border.color: Theme.line
                    ColumnLayout {
                        id: proposalColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: Theme.md
                        spacing: Theme.xs
                        Label {
                            text: modelData.canApply ? I18n.t("review.verified") : I18n.t("review.ambiguous")
                            color: modelData.canApply ? Theme.accent : Theme.warning
                            font.weight: Font.DemiBold
                        }
                        Label { Layout.fillWidth: true; text: I18n.t("review.from", I18n.isolate(modelData.beforePath)); color: Theme.muted; elide: Text.ElideMiddle }
                        Label { Layout.fillWidth: true; text: I18n.t("review.to", I18n.isolate(modelData.candidatePath)); color: Theme.ink; elide: Text.ElideMiddle }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            AtlasButton { text: I18n.t("review.dismiss"); onClicked: libraryController.dismissProposal(modelData.id) }
                            AtlasButton {
                                visible: modelData.canApply
                                kind: "primary"
                                text: I18n.t("review.apply")
                                onClicked: libraryController.applyProposal(modelData.id)
                            }
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: libraryController.pendingCount === 0
                    text: I18n.t("review.none")
                    color: Theme.muted
                }
            }
        }
    }
}
