import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Foxit-style File page (backstage, FOXIT_PARITY §1): a 210 px command list
// on the leading side; Open shows "Recent Documents" and "Computer". Items
// appear only when they work (Print and Properties arrive with N7).
Rectangle {
    id: stage

    property string page: "open"     // open | skins
    signal closeRequested()
    signal openFileRequested()
    signal openFolderRequested(string folder)   // the Open window, at this folder
    property var missing: ({})                  // recent files that are gone
    function lookAgain() { if (visible && page === "open") readerController.lookForFiles(preferences.recentFiles) }
    onPageChanged: lookAgain()
    Connections {
        target: readerController
        function onFilesMissing(paths) {
            const gone = {}
            for (const path of paths) gone[path] = true
            stage.missing = gone
        }
    }
    property var book: null                     // the ReaderTab in front, or null in the Library
    signal closeAllRequested()
    signal preferencesRequested()
    signal exitRequested()
    signal commandRequested(string command)   // one of the window's commands (Main.runCommand)

    color: Theme.raised
    Keys.onEscapePressed: closeRequested()

    // Keyboard and screen-reader focus moves into the page while it is shown
    // (otherwise keys went to the hidden document) and returns afterwards.
    // Meanwhile Tab must not reach what lies under it.
    property Item returnFocus: null
    property bool covering: false
    onVisibleChanged: {
        if (visible) {
            returnFocus = Window.activeFocusItem
            covering = true
            lookAgain()
            Qt.callLater(() => openItem.forceActiveFocus(Qt.OtherFocusReason))
            return
        }
        covering = false
        // At once: a window opened by the command gives the keyboard back to who has it now.
        if (returnFocus && returnFocus.visible && returnFocus.enabled) returnFocus.forceActiveFocus(Qt.OtherFocusReason)
        else pageRequested()
        returnFocus = null
    }
    signal pageRequested() // the keyboard has nowhere to go back to

    component StageItem: AbstractButton {
        id: stageItem
        property bool selected: false
        Layout.fillWidth: true
        Layout.leftMargin: 10
        Layout.rightMargin: 10
        implicitHeight: (Theme.touch ? 40 : 31) + Theme.scriptExtra
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onUpPressed: step(false)
        Keys.onDownPressed: step(true)
        // Up and Down go round the list the item is in.
        readonly property bool inStage: true
        function step(forward) {
            const items = Array.from(stageItem.parent.children).filter(one => one.inStage === true && one.visible && one.enabled).sort((a, b) => a.y - b.y)
            if (items.length > 0) items[(items.indexOf(stageItem) + (forward ? 1 : -1) + items.length) % items.length].forceActiveFocus(Qt.TabFocusReason)
        }
        Accessible.role: Accessible.MenuItem
        Accessible.name: text
        background: Rectangle {
            radius: Theme.radiusSmall
            color: stageItem.selected ? Theme.brand : stageItem.down ? Theme.pressed : stageItem.hovered ? Theme.hover : "transparent"
            border.width: Theme.markWidth(stageItem.visualFocus, stageItem.selected, stageItem.hovered)
            border.color: Theme.markColor(stageItem.visualFocus)
        }
        contentItem: Text {
            leftPadding: 15
            rightPadding: 15
            text: stageItem.text
            color: stageItem.selected ? Theme.accentText : stageItem.enabled ? Theme.ink : Theme.muted
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontBody
            font.weight: stageItem.selected ? Font.DemiBold : Font.Normal
            horizontalAlignment: Text.AlignLeft
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
    component StageDivider: Rectangle {
        Layout.fillWidth: true
        Layout.leftMargin: 12
        Layout.rightMargin: 12
        Layout.topMargin: 6
        Layout.bottomMargin: 6
        implicitHeight: 1
        color: Theme.spacing
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- command list
        Rectangle {
            Layout.preferredWidth: Theme.backstageListWidth - 1
            Layout.fillHeight: true
            color: Theme.rail
            Flickable { // a short window scrolls to the last commands
                id: commands
                anchors.fill: parent
                contentHeight: commandList.implicitHeight + 24
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                interactive: contentHeight > height
                ScrollBar.vertical: AtlasScrollBar {}
                readonly property Item focused: stage.Window.activeFocusItem // the arrow keys and Tab take the list along
                onFocusedChanged: {
                    if (!focused || focused.parent !== commandList) return
                    const top = focused.y + commandList.y
                    contentY = Math.max(0, Math.min(Math.max(contentY, top + focused.height + 12 - height), top - 12))
                }
                ColumnLayout {
                    id: commandList
                    y: 12
                    width: parent.width - (commands.interactive ? Theme.scrollBar - Theme.sm : 0)
                    spacing: 7   // Foxit: 31 px items on a 38 px pitch
                    StageItem { id: openItem; text: I18n.t("backstage.open"); selected: stage.page === "open"; onClicked: stage.page = "open" }
                    StageDivider {}
                    StageItem { text: I18n.t("save.qat"); enabled: stage.book !== null && stage.book.canSave; onClicked: stage.commandRequested("save") }
                    StageItem { text: I18n.t("save.copyNext"); enabled: stage.book !== null && stage.book.ready; onClicked: stage.commandRequested("saveAs") }
                    StageItem { text: I18n.t("save.copy"); enabled: stage.book !== null && stage.book.ready; onClicked: stage.commandRequested("saveCopy") }
                    StageItem { text: I18n.t("save.revert"); enabled: stage.book !== null && stage.book.canRevert; onClicked: stage.commandRequested("revert") }
                    StageDivider {}
                    StageItem {
                        text: I18n.t("backstage.close")
                        enabled: readerController.activeIndex >= 0
                        onClicked: { readerController.closeActive(); stage.closeRequested() }
                    }
                    StageItem {
                        text: I18n.t("backstage.closeAll")
                        enabled: readerController.hasSessions
                        onClicked: { stage.closeRequested(); stage.closeAllRequested() }
                    }
                    StageDivider {}
                    StageItem { text: I18n.t("backstage.skins"); selected: stage.page === "skins"; onClicked: stage.page = "skins" }
                    StageItem { text: I18n.t("backstage.preferences"); onClicked: stage.preferencesRequested() }
                    StageDivider {}
                    StageItem { text: I18n.t("cmd.about"); onClicked: stage.commandRequested("about") }
                    StageDivider {}
                    StageItem { text: I18n.t("backstage.exit"); onClicked: stage.exitRequested() }
                }
            }
        }
        Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: Theme.chromeLine }

        // ---- Open
        RowLayout {
            visible: stage.page === "open"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ColumnLayout {
                Layout.preferredWidth: stage.width < 900 ? 200 : 299 // the documents get the room
                Layout.maximumWidth: Layout.preferredWidth
                Layout.fillWidth: false
                Layout.fillHeight: true
                spacing: 4
                Label {
                    Layout.topMargin: 22
                    Layout.leftMargin: 24
                    Layout.bottomMargin: 18
                    text: I18n.t("backstage.open")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                }
                StageItem {
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    text: I18n.t("backstage.recent")
                    Accessible.selected: true
                    background: Rectangle { radius: Theme.radiusSmall; color: Theme.hover; border.width: parent.visualFocus ? 2 : 0; border.color: Theme.focusRing }
                    onClicked: recentList.enter()
                }
                StageItem {
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    text: I18n.t("backstage.computer")
                    onClicked: stage.openFileRequested()
                }
                Label {
                    Layout.leftMargin: 24
                    Layout.topMargin: 14
                    visible: preferences.recentFolders.length > 0
                    text: I18n.t("backstage.folders")
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
                Repeater {
                    model: preferences.recentFolders
                    delegate: StageItem {
                        id: folderItem
                        required property string modelData
                        readonly property bool pinned: preferences.pinnedFolders.indexOf(modelData) >= 0
                        Layout.leftMargin: 14
                        Layout.rightMargin: 14
                        text: I18n.content(modelData.split(/[\\/]/).pop() || modelData)
                        ToolTip.visible: hovered
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: I18n.path(modelData)
                        Accessible.description: I18n.path(modelData)
                        onClicked: stage.openFolderRequested(modelData)
                        IconImage {
                            visible: folderItem.pinned
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            source: Theme.icon("pin")
                            sourceSize.width: 14
                            sourceSize.height: 14
                            color: Theme.accent
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => folderMenu.popup(folderItem, point.position.x, point.position.y)
                        }
                        HoldTap { onHeld: (point) => folderMenu.popup(folderItem, point.x, point.y) }
                        Keys.onDeletePressed: preferences.removeRecentFolder(modelData)
                        Keys.onPressed: event => {
                            if (!AppState.isMenuKey(event)) return
                            folderMenu.popup(folderItem, 0, folderItem.height)
                            event.accepted = true
                        }
                        AtlasMenu {
                            id: folderMenu
                            AtlasMenuItem { iconName: "open"; text: I18n.t("action.open"); onTriggered: stage.openFolderRequested(folderItem.modelData) }
                            AtlasMenuItem {
                                iconName: "pin"
                                text: folderItem.pinned ? I18n.t("backstage.unpin") : I18n.t("backstage.pin")
                                onTriggered: preferences.setFolderPinned(folderItem.modelData, !folderItem.pinned)
                            }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { iconName: "copy"; text: I18n.t("tab.copyPath"); onTriggered: readerController.copyText(I18n.nativePath(folderItem.modelData)) }
                            AtlasMenuItem { iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showPathInFolder(folderItem.modelData) }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { iconName: "dismiss"; text: I18n.t("backstage.removeRecent"); onTriggered: preferences.removeRecentFolder(folderItem.modelData) }
                        }
                    }
                }
                Item { Layout.fillHeight: true }
            }
            Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: Theme.chromeLine }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                Label {
                    Layout.topMargin: 22
                    Layout.leftMargin: 28
                    Layout.bottomMargin: 12
                    text: I18n.t("backstage.recent")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                }
                AtlasSearchField {
                    id: recentSearch
                    Layout.leftMargin: 28
                    Layout.rightMargin: 28
                    Layout.bottomMargin: 12
                    Layout.fillWidth: true
                    Layout.maximumWidth: 320
                    visible: preferences.recentFiles.length > 0
                    placeholderText: I18n.t("backstage.findRecent")
                    Accessible.name: placeholderText
                    Keys.onDownPressed: recentList.enter()
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 28
                    Layout.rightMargin: 28
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    visible: recentList.count === 0
                    text: I18n.t(preferences.recentFiles.length > 0 ? "backstage.noMatch" : "backstage.noRecent")
                    color: Theme.muted
                }
                ListView {
                    id: recentList
                    Accessible.role: Accessible.List
                    Accessible.name: I18n.t("backstage.recent")
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.leftMargin: 28
                    Layout.rightMargin: 28
                    clip: true
                    // Pinned files first (Foxit: pin to the Recent list).
                    readonly property string words: I18n.fold(recentSearch.text.trim())
                    readonly property var found: preferences.recentFiles.filter(f => words.length === 0 || I18n.fold(f).indexOf(words) >= 0)
                    model: found.filter(f => preferences.pinnedFiles.indexOf(f) >= 0)
                        .concat(found.filter(f => preferences.pinnedFiles.indexOf(f) < 0))
                    // One stop for Tab; Up, Down, Home and End move in it.
                    activeFocusOnTab: count > 0
                    keyNavigationEnabled: true
                    currentIndex: -1
                    function enter() {
                        if (count === 0) return
                        currentIndex = 0
                        forceActiveFocus(Qt.TabFocusReason)
                    }
                    function drop(path) {
                        const at = currentIndex
                        const here = activeFocus
                        preferences.removeRecentFile(path)
                        currentIndex = Math.min(at, count - 1)
                        if (here && count > 0) forceActiveFocus(Qt.TabFocusReason)
                    }
                    onActiveFocusChanged: if (activeFocus && currentIndex < 0) currentIndex = 0
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Home) currentIndex = 0
                        else if (event.key === Qt.Key_End) currentIndex = count - 1
                        else return
                        event.accepted = true
                    }
                    ScrollBar.vertical: AtlasScrollBar {}
                    delegate: AbstractButton {
                        id: row
                        required property string modelData
                        readonly property string fileName: modelData.replace(/\\/g, "/").split("/").pop()
                        readonly property bool gone: stage.missing[modelData] === true
                        readonly property bool pinned: preferences.pinnedFiles.indexOf(modelData) >= 0
                        width: ListView.view.width - Theme.scrollBar
                        height: 54 + Theme.scriptExtra
                        hoverEnabled: true
                        focusPolicy: Qt.NoFocus
                        Accessible.role: Accessible.ListItem
                        Accessible.name: fileName
                        Accessible.description: whenOpened.text
                        onClicked: { readerController.openLocalPath(modelData); stage.closeRequested() }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => recentMenu.popup(row, point.position.x, point.position.y)
                        }
                        HoldTap { onHeld: (point) => recentMenu.popup(row, point.x, point.y) }
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        Keys.onDeletePressed: recentList.drop(modelData)
                        Keys.onPressed: event => {
                            if (!AppState.isMenuKey(event)) return
                            recentMenu.popup(row, 0, row.height)
                            event.accepted = true
                        }
                        AtlasMenu {
                            id: recentMenu
                            AtlasMenuItem { iconName: "open"; text: I18n.t("action.open"); onTriggered: { readerController.openLocalPath(row.modelData); stage.closeRequested() } }
                            AtlasMenuItem {
                                iconName: "pin"
                                text: row.pinned ? I18n.t("backstage.unpin") : I18n.t("backstage.pin")
                                onTriggered: preferences.setPinned(row.modelData, !row.pinned)
                            }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { iconName: "copy"; text: I18n.t("tab.copyPath"); onTriggered: readerController.copyText(I18n.nativePath(row.modelData)) }
                            AtlasMenuItem { iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showPathInFolder(row.modelData) }
                            AtlasMenuSeparator {}
                            AtlasMenuItem { iconName: "dismiss"; text: I18n.t("backstage.removeRecent"); onTriggered: recentList.drop(row.modelData) }
                        }
                        background: Rectangle {
                            color: row.down ? Theme.pressed : row.hovered ? Theme.hover : "transparent"
                            border.width: row.activeFocus ? 2 : 0
                            border.color: Theme.focusRing
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.hover }
                        }
                        contentItem: RowLayout {
                            spacing: 12
                            IconImage {
                                Layout.leftMargin: 8
                                source: Theme.icon("document")
                                sourceSize.width: 24
                                sourceSize.height: 24
                                color: Theme.muted
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: I18n.content(row.fileName)
                                    color: row.gone ? Theme.muted : Theme.ink
                                    elide: Text.ElideRight
                                    font.family: I18n.contentFamily(text)
                                    font.pixelSize: Theme.fontBody
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: I18n.path(row.modelData)
                                    color: Theme.muted
                                    elide: Text.ElideMiddle
                                    font.family: I18n.systemFamily
                                    font.pixelSize: Theme.fontCaption
                                }
                            }
                            Label {
                                id: whenOpened
                                text: row.gone ? I18n.t("backstage.missing")
                                               : CommentTools.dateText((preferences.recentFiles, preferences.recentDate(row.modelData)))
                                color: row.gone ? Theme.warning : Theme.muted
                                font.pixelSize: Theme.fontCaption
                            }
                            AtlasToolButton {
                                visible: row.pinned || row.hovered || row.activeFocus
                                focusPolicy: Qt.NoFocus
                                iconSize: 14
                                iconName: "pin"
                                iconColor: row.pinned ? Theme.accent : Theme.muted
                                choice: true
                                on: row.pinned
                                text: row.pinned ? I18n.t("backstage.unpin") : I18n.t("backstage.pin")
                                onClicked: preferences.setPinned(row.modelData, !row.pinned)
                            }
                            AtlasToolButton {
                                visible: row.hovered || row.activeFocus
                                focusPolicy: Qt.NoFocus
                                iconSize: 14
                                iconName: "dismiss"
                                text: I18n.t("backstage.removeRecent")
                                onClicked: recentList.drop(row.modelData)
                            }
                        }
                    }
                }
            }
        }

        // ---- Skins
        AtlasScrollView {
            id: skinsPage
            visible: stage.page === "skins"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: skinsPanel.implicitHeight + 44
            Item {
                width: skinsPage.availableWidth
                height: skinsPage.contentHeight
                Later {
                    id: skinsPanel
                    anchors.left: parent.left     // the right side in Arabic and Urdu
                    anchors.leftMargin: 28
                    y: 22
                    width: Math.min(560, parent.width - 56)
                    wanted: skinsPage.visible
                    SkinsPanel { showTitle: true }
                }
            }
        }
    }
}
