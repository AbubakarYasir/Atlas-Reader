import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Pages panel (Foxit navigation pane → Pages, N4.4): page thumbnails rendered
// in the background; the current page is outlined; click or Enter jumps there.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    required property var sessionId
    required property var bookmarks     // BookmarkModel
    property int marksChanged: 0        // bookmarks or results changed: ask again
    readonly property var revision: view ? view.documentRevision : 0

    color: Theme.panel

    Connections {
        target: panel.bookmarks
        function onHistoryChanged() { ++panel.marksChanged }
        function onStatusChanged() { ++panel.marksChanged }
    }
    Connections {
        target: panel.view
        function onSearchChanged() { marksTimer.start() }
    }
    Timer { id: marksTimer; interval: 200; onTriggered: ++panel.marksChanged }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        PanelTitle { text: I18n.t("panel.pages"); Layout.topMargin: Theme.sm; Layout.bottomMargin: Theme.sm }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            keyNavigationEnabled: true
            activeFocusOnTab: true
            model: panel.view ? panel.view.pageCount : 0
            readonly property int thumbWidth: 104
            cellWidth: Math.max(thumbWidth + 24, width / Math.max(1, Math.floor(width / (thumbWidth + 24))))
            cellHeight: thumbWidth * 1.42 + 34
            currentIndex: panel.view ? panel.view.currentPage - 1 : -1
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, GridView.Contain)
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: I18n.t("panel.pages")
            Keys.onReturnPressed: if (panel.view) panel.view.goToPage(currentIndex + 1)
            Keys.onEnterPressed: if (panel.view) panel.view.goToPage(currentIndex + 1)
            Keys.onPressed: (event) => AppState.listKey(grid, event)

            delegate: Item {
                id: cell
                required property int index
                readonly property bool current: panel.view && panel.view.currentPage === index + 1
                readonly property int turn: panel.view ? panel.view.rotation : 0   // the pictures turn with the pages
                readonly property size points: turn >= 0 && panel.view ? panel.view.pageSizePoints(index + 1) : Qt.size(612, 792)
                // In whole pixels of the screen, so that the picture is not stretched.
                readonly property size shown: {
                    const dpr = Screen.devicePixelRatio
                    const tall = points.height / Math.max(1, points.width)
                    const most = grid.thumbWidth * 1.42 - 2
                    const wide = Math.min(grid.thumbWidth - 2, most / tall)
                    return Qt.size(Math.round(wide * dpr) / dpr, Math.round(wide * tall * dpr) / dpr)
                }
                // The comments on the page, drawn again a moment after the last change.
                property int changes: 0
                readonly property var picture: panel.view && panel.revision >= 0 && changes >= 0 ? panel.view.pagePicture(index) : 0
                Connections {
                    target: panel.view
                    function onPagePictureChanged(page) { if (page === cell.index) settle.restart() }
                }
                Timer { id: settle; interval: 300; onTriggered: ++cell.changes }
                width: GridView.view.cellWidth
                height: GridView.view.cellHeight
                Accessible.role: Accessible.ListItem
                readonly property bool marked: panel.marksChanged >= 0 && panel.bookmarks.pageHasBookmark(index)
                readonly property bool hasResult: panel.marksChanged >= 0 && !!panel.view && panel.view.pageHasHits(index)
                Accessible.name: [I18n.t("panel.pageA11y", AppState.pageLabel(panel.view, index + 1)), marked ? I18n.t("find.inBookmark") : "",
                                  hasResult ? I18n.t("find.results") : ""].filter(s => s.length > 0).join(", ")
                Accessible.selected: current

                Rectangle { // where the arrow keys are; Enter goes there
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: grid.activeFocus && cell.GridView.isCurrentItem && atlasAccessibility.keyboardInUse
                    radius: Theme.radiusSmall
                    color: "transparent"
                    border.width: 2
                    border.color: Theme.focusRing
                }
                Rectangle {
                    id: frame
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 8
                    width: grid.thumbWidth + 6
                    height: cell.shown.height + 8
                    color: "transparent"
                    border.width: cell.current ? 2 : (hover.hovered ? 1 : 0)
                    border.color: cell.current ? Theme.accent : Theme.buttonBorder
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 3
                        color: Theme.readingPaper[Theme.pageColors]
                        border.color: Theme.line
                        Image {
                            readonly property bool sideways: cell.turn % 180 !== 0
                            anchors.centerIn: parent
                            width: sideways ? cell.shown.height : cell.shown.width
                            height: sideways ? cell.shown.width : cell.shown.height
                            rotation: cell.turn
                            asynchronous: true
                            cache: true
                            retainWhileLoading: true   // the old picture stays while a saved file is read
                            fillMode: Image.PreserveAspectFit
                            sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
                            source: panel.sessionId > 0 && cell.GridView.isCurrentItem !== undefined
                                ? "image://atlasthumb/" + panel.sessionId + "/" + panel.revision + "/" + (cell.index + 1) + "/" + Theme.pageColors + "/" + cell.picture
                                  + (Theme.pageColors === 5 ? "/" + ("" + Theme.pagePaper + Theme.pageInk).replace(/#/g, "") : "") // drawn anew for other colours
                                : ""
                        }
                    }
                }
                // The part of the page in view (Foxit's box); dragging it moves the page.
                Rectangle {
                    readonly property rect part: {
                        if (!panel.visible || !panel.view) return Qt.rect(0, 0, 0, 0)
                        panel.view.contentX; panel.view.contentY; panel.view.zoom; panel.view.width; panel.view.height
                        return panel.view.partInView(cell.index + 1)
                    }
                    visible: part.width > 0 && part.width * part.height < 0.95
                    x: frame.x + 3 + part.x * (frame.width - 6)
                    y: frame.y + 3 + part.y * (frame.height - 6)
                    width: Math.max(8, part.width * (frame.width - 6))
                    height: Math.max(8, part.height * (frame.height - 6))
                    color: Qt.alpha(Theme.accent, 0.08)
                    border.width: 1
                    border.color: Theme.accent
                    MouseArea {
                        property point held   // from the middle of the box to where it was taken
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.SizeAllCursor
                        onPressed: (mouse) => held = Qt.point(mouse.x - width / 2, mouse.y - height / 2)
                        onPositionChanged: (mouse) => {
                            const at = mapToItem(frame, mouse.x - held.x, mouse.y - held.y)
                            panel.view.centreOn(cell.index + 1, (at.x - 3) / (frame.width - 6), (at.y - 3) / (frame.height - 6))
                        }
                    }
                }
                Row { // what is on the page: a bookmark, search results
                    anchors.right: frame.right
                    anchors.verticalCenter: pageName.verticalCenter
                    spacing: 2
                    Repeater {
                        model: [cell.marked ? "bookmark" : "", cell.hasResult ? "search" : ""].filter(name => name.length > 0)
                        delegate: IconImage {
                            required property string modelData
                            source: Theme.icon(modelData)
                            sourceSize: Qt.size(12, 12)
                            color: Theme.muted
                        }
                    }
                }
                Text {
                    id: pageName
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: frame.bottom
                    anchors.topMargin: 3
                    text: AppState.pageLabel(panel.view, cell.index + 1)
                    color: cell.current ? Theme.accent : Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: if (panel.view) panel.view.goToPage(cell.index + 1) }
            }
        }
    }
}
