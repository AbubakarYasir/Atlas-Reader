import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Foxit-style title bar (FOXIT_PARITY §1): 48 px, app mark, Quick Access
// Toolbar, file name, then window buttons. Colourful skin tints it with the
// theme colour. Dragging moves the window through the system (keeps Windows
// snap); double-click maximizes. With --native-frame the system draws the
// caption and this bar hides its window buttons.
Rectangle {
    id: bar

    signal openPdfRequested()
    signal saveRequested()
    signal undoRequested()
    signal updateRequested()
    signal redoRequested()
    property string placeTitle: ""
    property bool canSave: false
    property bool canUndo: false
    property bool canRedo: false
    property string undoStep: "" // what Undo and Redo would take back or bring back
    property string redoStep: ""
    property bool hasDocument: false
    property var whyNot: (id) => ""
    property var settingsFor: (words, most) => []
    property var bookmarks: null
    signal commandRequested(string command)
    signal bookRequested(string documentId, string path)
    signal bookmarkRequested(var found)
    signal textRequested(string words)
    // Command Center (Alt+Q), parked right of the file name like Foxit's search.
    readonly property alias commandCenter: center
    readonly property alias card: helpCard
    HelpCard { id: helpCard; bar: bar }
    function openSearch() { center.open() }
    property bool customFrame: true
    readonly property var win: Window.window
    readonly property bool maximized: win !== null && win.visibility === Window.Maximized

    implicitHeight: Theme.titleBarHeight
    color: Theme.titleBar
    function languageQa() { languageButton.openMenu() } // visual QA (--show)
    Accessible.role: Accessible.TitleBar
    Accessible.name: I18n.t("app.name")

    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.titleBarTinted ? Qt.darker(Theme.titleBar, 1.15) : Theme.chromeLine }

    // Drag area underneath the controls.
    MouseArea {
        anchors.fill: parent
        enabled: bar.customFrame
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property point from
        onPressed: (mouse) => from = Qt.point(mouse.x, mouse.y)
        // Only a drag moves the window: a move begun by the press would swallow a double click.
        onPositionChanged: (mouse) => {
            if ((pressedButtons & Qt.LeftButton) && bar.win
                    && Math.abs(mouse.x - from.x) + Math.abs(mouse.y - from.y) >= Qt.styleHints.startDragDistance / 2) bar.win.startSystemMove()
        }
        onClicked: (mouse) => { if (mouse.button === Qt.RightButton) atlasFrame.showSystemMenu() }
        onDoubleClicked: (mouse) => { if (mouse.button === Qt.LeftButton) atlasFrame.toggleMaximized() }
    }

    RowLayout {
        anchors.fill: parent
        anchors.bottomMargin: 1
        spacing: 0

        Image {
            Layout.leftMargin: 12
            Layout.rightMargin: 11
            source: "assets/branding/atlas-reader-icon-18.svg"
            sourceSize.width: 18
            sourceSize.height: 18
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            fillMode: Image.PreserveAspectFit
            smooth: true
            Accessible.ignored: true
            MouseArea { // as in every Windows program: a click opens the window's menu, a double click closes it
                anchors.fill: parent
                anchors.margins: -8
                enabled: bar.customFrame
                onPressed: atlasFrame.showSystemMenu(true)
            }
        }
        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 16; color: Qt.alpha(Theme.titleBarText, 0.45) }

        // Quick Access Toolbar
        Row {
            Layout.leftMargin: 6
            spacing: 0
            AtlasIconButton {
                implicitWidth: Theme.qatButton
                implicitHeight: Theme.qatButton
                iconSize: 20
                iconName: "folder_open"
                iconColor: Theme.titleBarText
                hoverColor: Theme.titleBarHover
                cornerRadius: Theme.radiusSmall
                text: I18n.t("backstage.open")
                help: I18n.t("help.open")
                shortcutHint: "Ctrl+O"
                onClicked: bar.openPdfRequested()
            }
            // Save puts this book's bookmarks into the PDF (N5.4); Undo/Redo
            // act on its bookmark edits (N5.3).
            AtlasIconButton {
                implicitWidth: Theme.qatButton
                implicitHeight: Theme.qatButton
                iconSize: 20
                iconName: "save"
                iconColor: Theme.titleBarText
                hoverColor: Theme.titleBarHover
                cornerRadius: Theme.radiusSmall
                enabled: bar.canSave
                text: I18n.t("save.qat")
                help: I18n.t("help.save")
                shortcutHint: "Ctrl+S"
                onClicked: bar.saveRequested()
            }
            AtlasIconButton {
                implicitWidth: Theme.qatButton
                implicitHeight: Theme.qatButton
                iconSize: 20
                iconName: "arrow_undo"
                iconColor: Theme.titleBarText
                hoverColor: Theme.titleBarHover
                cornerRadius: Theme.radiusSmall
                enabled: bar.canUndo
                text: I18n.t("action.undo")
                help: bar.undoStep || I18n.t("help.undo")
                shortcutHint: "Ctrl+Z"
                onClicked: bar.undoRequested()
            }
            AtlasIconButton {
                implicitWidth: Theme.qatButton
                implicitHeight: Theme.qatButton
                iconSize: 20
                iconName: "arrow_redo"
                iconColor: Theme.titleBarText
                hoverColor: Theme.titleBarHover
                cornerRadius: Theme.radiusSmall
                enabled: bar.canRedo
                text: I18n.t("action.redo")
                help: bar.redoStep || I18n.t("help.redo")
                shortcutHint: "Ctrl+Y"
                onClicked: bar.redoRequested()
            }
            AtlasIconButton {
                implicitWidth: Theme.qatButton
                implicitHeight: Theme.qatButton
                iconSize: 20
                iconName: preferences.touchMode ? "tablet" : "hand_left"
                iconColor: Theme.titleBarText
                hoverColor: Theme.titleBarHover
                cornerRadius: Theme.radiusSmall
                text: I18n.t("cmd.mouseTouch")
                help: I18n.t(preferences.touchMode ? "help.mouseMode" : "help.touchMode")
                Accessible.checkable: true
                Accessible.checked: preferences.touchMode
                onClicked: preferences.touchMode = !preferences.touchMode
            }
        }
        Rectangle { Layout.leftMargin: 6; Layout.preferredWidth: 1; Layout.preferredHeight: 16; color: Qt.alpha(Theme.titleBarText, 0.45) }

        IconImage {
            Layout.leftMargin: 14
            source: Theme.icon(bar.placeTitle.length > 0 ? "document" : "library")
            sourceSize.width: 16
            sourceSize.height: 16
            color: Theme.titleBarText
        }
        Label {
            Layout.leftMargin: 8
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: bar.placeTitle.length > 0 ? I18n.content(bar.placeTitle) : I18n.t("library.title")
            color: Theme.titleBarText
            elide: Text.ElideMiddle
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            font.pixelSize: Theme.fontCaption
        }

        CommandCenter {
            id: center
            Layout.preferredWidth: implicitWidth
            Layout.preferredHeight: Theme.qatButton
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: bar.customFrame ? 6 : 10
            hasDocument: bar.hasDocument
            whyNot: bar.whyNot
            settingsFor: bar.settingsFor
            bookmarks: bar.bookmarks
            onCommandRequested: (command) => bar.commandRequested(command)
            onBookRequested: (documentId, path) => bar.bookRequested(documentId, path)
            onBookmarkRequested: (found) => bar.bookmarkRequested(found)
            onTextRequested: (words) => bar.textRequested(words)
        }
        AtlasIconButton {
            id: languageButton
            Layout.rightMargin: bar.customFrame ? 6 : 10
            implicitWidth: Theme.qatButton
            implicitHeight: Theme.qatButton
            iconSize: 20
            iconName: "local_language"
            iconColor: Theme.titleBarText
            hoverColor: Theme.titleBarHover
            cornerRadius: Theme.radiusSmall
            text: I18n.t("prefs.languageGroup")
            onClicked: openMenu()
            function openMenu() { languageMenu.popup(languageButton, 0, height) }
            AtlasMenu {
                id: languageMenu
                objectName: "languageMenu"
                Repeater {
                    model: I18n.languages
                    delegate: AtlasMenuItem {
                        required property var modelData
                        text: modelData.name
                        choice: true
                        on: I18n.language === modelData.code
                        onTriggered: preferences.language = modelData.code
                    }
                }
            }
        }
        // An update waits for the reader. It stays until the update is installed or skipped.
        AtlasIconButton {
            visible: updates.waitingVersion.length > 0
            Layout.rightMargin: bar.customFrame ? 6 : 10
            implicitWidth: Theme.qatButton
            implicitHeight: Theme.qatButton
            iconSize: 20
            iconName: "arrow_sync"
            iconColor: Theme.titleBarText
            hoverColor: Theme.titleBarHover
            cornerRadius: Theme.radiusSmall
            text: I18n.t("updates.available.short")
            help: I18n.t(updates.state === "ready" ? "updates.ready" : "updates.foundNotice", I18n.ltr(updates.waitingVersion))
            onClicked: bar.updateRequested()
            Rectangle { // the mark of something new
                x: parent.width - width - 4
                y: 4
                width: 7
                height: 7
                radius: width / 2
                color: Theme.titleBarText
                Accessible.ignored: true
            }
        }
        Rectangle { visible: bar.customFrame; Layout.rightMargin: 4; Layout.preferredWidth: 1; Layout.preferredHeight: 16; color: Qt.alpha(Theme.titleBarText, 0.45) }

        // Window buttons (minimize, maximize/restore, close).
        Row {
            visible: bar.customFrame
            Layout.fillHeight: true
            spacing: 0
            Repeater {
                model: [
                    { icon: "subtract", key: "window.minimize", action: 0 },
                    { icon: bar.maximized ? "square_multiple" : "maximize", key: bar.maximized ? "window.restore" : "window.maximize", action: 1 },
                    { icon: "dismiss", key: "window.close", action: 2 }
                ]
                delegate: AbstractButton {
                    id: caption
                    required property var modelData
                    readonly property bool maximize: modelData.action === 1
                    // Windows 11 takes the mouse over the maximise button, to offer its snap layouts.
                    readonly property bool lit: hovered || maximize && atlasFrame.maximizeHovered
                    readonly property bool held: down || maximize && atlasFrame.maximizePressed
                    Component.onCompleted: if (maximize) atlasFrame.maximizeButton = caption
                    width: Theme.captionButton
                    height: bar.height - 1
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: I18n.t(modelData.key)
                    ToolTip.visible: hovered
                    ToolTip.delay: Theme.tipDelay
                    ToolTip.text: I18n.t(modelData.key)
                    onClicked: {
                        if (!bar.win) return
                        if (modelData.action === 0) bar.win.showMinimized()
                        else if (maximize) atlasFrame.toggleMaximized()
                        else bar.win.close()
                    }
                    background: Rectangle {
                        color: caption.modelData.action === 2 && caption.hovered ? Theme.closeHover
                            : caption.held ? Qt.darker(Theme.titleBarHover, 1.1)
                            : caption.lit ? Theme.titleBarHover : "transparent"
                    }
                    contentItem: Item {
                        IconImage {
                            anchors.centerIn: parent
                            source: Theme.icon(caption.modelData.icon)
                            sourceSize.width: 16
                            sourceSize.height: 16
                            color: caption.modelData.action === 2 && caption.hovered ? Theme.closeHoverText : Theme.titleBarText
                        }
                    }
                }
            }
        }
    }
}
