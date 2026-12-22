import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Foxit-style document tab bar (FOXIT_PARITY §1): 28 px tabs with 1 px
// dividers, 124 px or as wide as the name while there is room; the Library is
// the pinned first tab (Foxit's Start tab); the active tab takes the page
// colour and shows its close button; the overflow button lists every open tab.
Rectangle {
    id: bar

    implicitHeight: Theme.tabBarHeight + 1
    color: Theme.sunken
    signal openPdfRequested()
    signal closeAllRequested()

    // The keyboard goes from tab to tab; Enter shows the one it is on. -1 is the Library.
    function focusTab(index) {
        if (index < -1 || index >= tabList.count) return
        if (index >= 0) tabList.positionViewAtIndex(index, ListView.Contain)
        const tab = index < 0 ? libraryTab : tabList.itemAtIndex(index)
        if (tab) tab.forceActiveFocus(Qt.TabFocusReason)
    }
    function showTab(index) {
        if (index < -1 || index >= tabList.count) return
        if (index < 0) readerController.showLibrary()
        else readerController.activeIndex = index
    }

    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.chromeLine }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.chromeLine; z: -1 }

    component DocTab: AbstractButton {
        id: tabItem
        property bool active: false
        property bool closable: true
        property int place: -1
        // The whole name while the tabs fit side by side; the star and the close button have their room.
        readonly property int wholeWidth: Math.ceil(tabLabel.implicitWidth) + 56
        property string contentText: ""
        property string path: ""
        property bool unsaved: false    // work that is not in the PDF yet
        signal closeRequested()
        width: Theme.docTabWidth
        height: Theme.tabBarHeight
        hoverEnabled: true
        focusPolicy: active ? Qt.StrongFocus : Qt.ClickFocus // one stop for Tab
        Accessible.role: Accessible.PageTab
        Accessible.name: contentText
        Accessible.description: unsaved ? I18n.t("tab.unsaved") : ""
        Accessible.selected: active
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onPressed: event => {
            event.accepted = true
            if (AppState.isMenuKey(event)) contextMenuRequested(true)
            else if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier) event.accepted = false
            else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) bar.focusTab(place + (event.key === Qt.Key_Right !== I18n.rtl ? 1 : -1))
            else if (event.key === Qt.Key_Home) bar.focusTab(-1)
            else if (event.key === Qt.Key_End) bar.focusTab(tabList.count - 1)
            else event.accepted = false
        }
        onDoubleClicked: if (closable && preferences.doubleClickClosesTab) closeRequested()
        signal contextMenuRequested(bool byKeyboard)
        TapHandler { acceptedButtons: Qt.MiddleButton; onTapped: if (tabItem.closable) tabItem.closeRequested() }
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: tabItem.contextMenuRequested(false) }
        HoldTap { onHeld: tabItem.contextMenuRequested(false) }
        // Two editions may have one name; the folder tells them apart.
        ToolTip.visible: (hovered || visualFocus) && path.length > 0
        ToolTip.delay: Theme.tipDelay
        ToolTip.text: I18n.path(path) + (unsaved ? "\n" + I18n.t("tab.unsaved") : "")

        background: Rectangle {
            color: tabItem.active ? Theme.raised : tabItem.down ? Theme.pressed : tabItem.hovered ? Theme.hover : Theme.docTab
            Rectangle { // divider
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.line
            }
            Rectangle {
                anchors.fill: parent
                visible: tabItem.visualFocus
                color: "transparent"
                border.width: 2
                border.color: Theme.focusRing
            }
        }
        contentItem: RowLayout {
            spacing: 4
            Label {
                id: tabLabel
                Layout.leftMargin: 8
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.content(tabItem.contentText)
                color: tabItem.active ? Theme.brand : Theme.ink
                elide: Text.ElideMiddle // volumes of one work differ at the end
                font.family: I18n.contentFamily(text) || I18n.uiFamily
                font.pixelSize: Theme.fontCaption
            }
            Label {
                visible: tabItem.unsaved
                text: "*"
                color: tabLabel.color
                font.pixelSize: Theme.fontCaption
                Layout.rightMargin: tabItem.active || tabItem.hovered ? 0 : 8
                Accessible.ignored: true
            }
            AtlasToolButton {
                visible: tabItem.closable && (tabItem.active || tabItem.hovered)
                Layout.rightMargin: 1
                implicitWidth: Theme.touch ? Theme.tabBarHeight : 24
                implicitHeight: implicitWidth
                iconSize: 12
                iconName: "dismiss"
                text: I18n.t("tab.close", tabItem.contentText)
                shortcutHint: "Ctrl+W"
                onClicked: tabItem.closeRequested()
            }
        }
    }

    WheelHandler {
        property int turned: 0
        enabled: preferences.wheelSwitchesTabs
        onWheel: event => {
            turned += event.angleDelta.y
            if (Math.abs(turned) < 120) return // a touchpad sends many small turns
            bar.showTab(readerController.activeIndex + (turned < 0 ? 1 : -1))
            turned = 0
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        spacing: 0

        DocTab {
            id: libraryTab
            Layout.preferredWidth: Theme.docTabWidth
            Layout.fillHeight: true
            active: readerController.activeIndex < 0
            closable: false
            contentText: I18n.t("nav.library")
            onClicked: readerController.showLibrary()
            onContextMenuRequested: byKeyboard => { if (byKeyboard) barMenu.popup(this, 0, height); else barMenu.popup() }
        }

        ListView {
            id: tabList
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: ListView.Horizontal
            clip: true
            interactive: false
            Accessible.role: Accessible.PageTabList
            Accessible.name: I18n.t("panel.openTabs")
            model: readerController
            currentIndex: readerController.activeIndex
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: DocTab {
                required property int index
                required property string title
                required property string status
                required property string sourcePath
                required unsaved
                path: sourcePath
                active: index === readerController.activeIndex
                place: index
                width: Math.max(Theme.docTabWidth, Math.min(wholeWidth, Math.floor(tabList.width / tabList.count), Theme.docTabWidest))
                contentText: status === "loading" ? title + "…" : title
                onClicked: readerController.activeIndex = index
                onCloseRequested: readerController.closeAt(index)
                onContextMenuRequested: byKeyboard => {
                    tabMenu.tabIndex = index
                    if (byKeyboard) tabMenu.popup(this, 0, height)
                    else tabMenu.popup()
                }
            }
            AtlasMenu { // Foxit tab context menu
                id: tabMenu
                // Left and right as the reader sees them: tabs run from right to left in Arabic and Urdu.
                property int tabIndex: -1
                readonly property bool hasLater: tabIndex < tabList.count - 1
                AtlasMenuItem { iconName: "dismiss"; text: I18n.t("tab.closeThis") + "\tCtrl+W"; onTriggered: readerController.closeAt(tabMenu.tabIndex) }
                AtlasMenuItem { text: I18n.t("tab.closeOthers"); applies: tabList.count > 1; onTriggered: readerController.closeOthers(tabMenu.tabIndex) }
                AtlasMenuItem { text: I18n.t("tab.closeLeft"); applies: I18n.rtl ? tabMenu.hasLater : tabMenu.tabIndex > 0; onTriggered: I18n.rtl ? readerController.closeRight(tabMenu.tabIndex) : readerController.closeLeft(tabMenu.tabIndex) }
                AtlasMenuItem { text: I18n.t("tab.closeRight"); applies: I18n.rtl ? tabMenu.tabIndex > 0 : tabMenu.hasLater; onTriggered: I18n.rtl ? readerController.closeLeft(tabMenu.tabIndex) : readerController.closeRight(tabMenu.tabIndex) }
                AtlasMenuItem { applies: tabList.count > 1; text: I18n.t("tab.closeAll"); onTriggered: bar.closeAllRequested() }
                AtlasMenuItem { iconName: "history"; applies: readerController.canReopen; text: I18n.t("tab.reopen") + "\tCtrl+Shift+T"; onTriggered: readerController.reopenClosed() }
                AtlasMenuSeparator {}
                AtlasMenuItem { iconName: "copy"; text: I18n.t("tab.copyPath"); onTriggered: readerController.copyPathAt(tabMenu.tabIndex) }
                AtlasMenuItem { iconName: "folder_open"; text: I18n.t("tab.showInFolder"); onTriggered: readerController.showInFolderAt(tabMenu.tabIndex) }
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: point => { if (!tabList.itemAt(point.position.x + tabList.contentX, point.position.y)) barMenu.popup() }
            }
            AtlasMenu { // the Library tab and the empty part of the bar
                id: barMenu
                AtlasMenuItem { iconName: "folder_open"; text: I18n.t("action.openPdf") + "\tCtrl+O"; onTriggered: bar.openPdfRequested() }
                AtlasMenuItem { iconName: "history"; applies: readerController.canReopen; text: I18n.t("tab.reopen") + "\tCtrl+Shift+T"; onTriggered: readerController.reopenClosed() }
                AtlasMenuItem { applies: tabList.count > 0; text: I18n.t("tab.closeAll") + "\tCtrl+Shift+W"; onTriggered: bar.closeAllRequested() }
            }
            WheelHandler {
                enabled: !preferences.wheelSwitchesTabs
                onWheel: (event) => {
                    if (tabList.contentWidth <= tabList.width) return
                    const first = tabList.originX      // negative when the tabs run right to left
                    const step = I18n.rtl ? event.angleDelta.y : -event.angleDelta.y
                    tabList.contentX = Math.max(first, Math.min(first + tabList.contentWidth - tabList.width, tabList.contentX + step))
                }
            }
        }

        AtlasToolButton {
            Layout.rightMargin: 4
            implicitHeight: Math.min(Theme.toolButton, Theme.tabBarHeight)
            iconSize: 14
            iconName: "chevron_down"
            text: I18n.t("tabs.all")
            onClicked: allTabs.popup(this, 0, height)
            AtlasMenu {
                id: allTabs
                AtlasMenuItem {
                    text: I18n.t("nav.library")
                    choice: true
                    on: readerController.activeIndex < 0
                    onTriggered: readerController.showLibrary()
                }
                Instantiator {
                    model: readerController
                    delegate: AtlasMenuItem {
                        required property int index
                        required property string title
                        required property bool unsaved
                        text: I18n.contentIn(title, I18n.uiFamily) + (unsaved ? " *" : "")
                        Accessible.name: title
                        Accessible.description: unsaved ? I18n.t("tab.unsaved") : ""
                        choice: true
                        on: index === readerController.activeIndex
                        onTriggered: readerController.activeIndex = index
                    }
                    onObjectAdded: (index, object) => allTabs.insertItem(index + 1, object)
                    onObjectRemoved: (index, object) => allTabs.removeItem(object)
                }
            }
        }
    }
}
