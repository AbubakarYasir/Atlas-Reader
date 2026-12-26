import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts

// Preferences (Foxit: File → Preferences, Ctrl+K). A separate, modal window
// owned by the main window, with the system title bar: it moves, resizes and
// closes like any Windows dialog, and the reading window behind it is not
// dimmed or covered.
//
// Changes are staged: nothing takes effect until OK or Apply. Cancel, Esc and
// the title bar's close button discard what was not applied. Buttons that do
// something at once (Set as Default, Check Now, Clear History) are actions,
// not settings, and say so by being buttons.
ApplicationWindow {
    id: win
    objectName: "preferences"

    property string page: "general"
    property bool placed: false
    signal checkUpdatesRequested()

    title: I18n.t("prefs.title")
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowSystemMenuHint | Qt.WindowCloseButtonHint
    modality: Qt.ApplicationModal
    readonly property bool compact: true // small controls and text, as in DialogWindow
    // On a small screen at a large scale it is no larger than the screen.
    width: Math.min(780, Screen.desktopAvailableWidth - 16)
    height: Math.min(560, Screen.desktopAvailableHeight - 40)
    minimumWidth: Math.min(620, width)
    minimumHeight: Math.min(420, height)
    color: Theme.raised

    font.family: I18n.uiFamily
    font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
    palette: Theme.whole(Theme.dialogPalette)
    LayoutMirroring.enabled: I18n.rtl
    LayoutMirroring.childrenInherit: true

    readonly property var categories: [
        { id: "general", key: "prefs.general", words: "startup restore session tabs reopen touch default pdf reader snapshot picture resolution dpi single key shortcuts letters" },
        { id: "documents", key: "prefs.documents", words: "open restore position page last view reopen" },
        { id: "history", key: "prefs.history", words: "recent history clear" },
        { id: "languages", key: "prefs.languages", words: "language english arabic urdu العربية اردو" },
        { id: "pageDisplay", key: "prefs.pageDisplay", words: "page layout zoom facing continuous single fit reading direction right to left rtl reverse" },
        { id: "search", key: "prefs.search.title", words: "search find case whole words arabic" },
        { id: "commenting", key: "prefs.commenting", words: "comment annotation tool pencil eraser highlight join strokes pop-up note marked words" },
        { id: "tablet", key: "prefs.tablet", words: "tablet pen stylus pressure steady shake wacom surface" },
        { id: "skins", key: "prefs.skins", words: "skin theme dark light colour color" },
        { id: "accessibility", key: "prefs.accessibility", words: "reading colours colors contrast sepia night keyboard cursor caret f7 ruler line focus" },
        { id: "identity", key: "prefs.identity", words: "identity name organization organisation email author" },
        { id: "security", key: "prefs.security", words: "security protected signed signature password permissions check" },
        { id: "updates", key: "prefs.updates", words: "update updater version check github new" }
    ]
    // Foxit lists categories alphabetically, in the interface language.
    readonly property var sortedCategories: {
        const language = I18n.language
        return categories.slice().sort((a, b) => I18n.t(a.key).localeCompare(I18n.t(b.key), language))
    }
    readonly property var shownCategories: {
        const q = I18n.fold(searchField.text.trim())
        return sortedCategories.filter(c => q.length === 0 || holds(I18n.t(c.key), q) || holds(c.words, q) || found(c.id, q).length > 0)
    }
    function holds(text, folded) { return I18n.fold(text).indexOf(folded) >= 0 }
    readonly property var pageIds: ["general", "documents", "history", "languages", "pageDisplay", "search", "skins",
                                    "accessibility", "identity", "security", "updates", "commenting", "tablet"]
    // The parts of a page that say what was looked for: each group, box, button and line of words.
    function found(id, folded) {
        const hits = []
        const look = item => {
            if (item.cursorPosition !== undefined) return // what the reader typed is no setting
            const group = item.title !== undefined
            const words = group ? item.title : item.text
            if (typeof words === "string" && words.length > 0 && holds(words, folded)) hits.push(group ? item.label : item)
            if (group || !words) for (const child of item.children) if (!group || child !== item.label) look(child)
        }
        look(pages.itemAt(pageIds.indexOf(id)))
        return hits
    }
    // For the search in the title bar: the settings that hold these words, with their page.
    function setQuery(text) { searchField.text = text } // visual QA (--show preferences::<text>)
    function settingsWith(words, most) {
        const q = I18n.fold(words.trim())
        const rows = []
        for (const c of q.length > 1 ? sortedCategories : [])
            for (const item of found(c.id, q))
                if (rows.length < most && item.text && (item.checkable || item.down !== undefined)) rows.push({ page: c.id, title: item.text, detail: I18n.t(c.key) })
        return rows
    }
    readonly property string pageTitle: {
        const found = categories.find(c => c.id === win.page)
        return found ? I18n.t(found.key) : ""
    }

    // ---- staged values: loaded when the window opens, written by OK / Apply
    QtObject {
        id: draft
        property bool restoreSession
        property bool touchMode
        property bool rememberPosition
        property int defaultPageDisplay
        property int defaultZoom
        property int defaultZoomPercent
        property int openingPanel
        property bool printedNumbers
        property bool readingRuler
        property bool handSelectsText
        property bool textBar
        property bool scrollLock
        property bool webAddresses
        property int defaultReadingDirection
        property bool searchMatchCase
        property bool searchWholeWords
        property bool searchDiacritics
        property bool keepZoom
        property bool bookView
        property int snapshotDpi
        property int recentLimit
        property string language
        property string themeMode
        property string skin
        property int themeColor
        property int readingColors
        property bool contrastPages
        property color ownPaper
        property color ownInk
        property bool pageGaps
        property bool recheckOnReturn
        property bool showDocumentStatus
        property int updateCheckDays
        property bool installUpdates
        property bool welcomeAgain
        property bool askBeforeSave
        property bool askBeforeClose
        property bool recentTabOrder
        property bool wheelSwitchesTabs
        property bool doubleClickClosesTab
        property bool askBeforeCloseAll
        property bool textCursor
        property var trustedSites: []
        property string identityName
        property string identityOrganization
        property string identityEmail
        property bool keepTool
        property bool wordsInNote
        property bool commentBar
        property bool noteSigns
        property bool notesFollow
        property string noteFont
        property bool inkChooses
        property bool openNewNotes
        property bool tidyShapes
        property int noteTextSize
        property var colorNames: ({})
        property bool singleKeys
        property bool eraserPartial
        property int joinStrokesMs
        property bool penPressure
        property int pressureResponse
        property bool steadyPen
        property int penButton
        property bool hasHistory
        property bool historyCleared
    }
    // Settings that are one plain value; the others are named in each function.
    readonly property var plain: [
        "touchMode", "rememberPosition", "defaultPageDisplay", "defaultZoom", "defaultReadingDirection",
        "searchMatchCase", "searchWholeWords", "searchDiacritics", "keepZoom", "bookView",
        "snapshotDpi", "recentLimit", "themeMode", "skin", "themeColor",
        "pageGaps", "recheckOnReturn", "showDocumentStatus", "updateCheckDays", "installUpdates",
        "askBeforeSave", "welcomeAgain", "askBeforeClose", "identityName", "identityOrganization", "identityEmail",
        "keepTool", "wordsInNote", "commentBar", "openNewNotes", "tidyShapes", "noteSigns", "notesFollow", "noteFont", "inkChooses",
        "noteTextSize", "singleKeys", "eraserPartial", "joinStrokesMs", "penPressure",
        "pressureResponse", "steadyPen", "penButton", "recentTabOrder", "wheelSwitchesTabs",
        "doubleClickClosesTab", "askBeforeCloseAll", "textCursor", "defaultZoomPercent", "openingPanel",
        "printedNumbers", "handSelectsText", "scrollLock", "webAddresses", "textBar", "contrastPages", "readingRuler"
    ]
    readonly property var questions: ["askBeforeSave", "askBeforeClose", "askBeforeCloseAll"]
    function load() {
        for (const name of plain) draft[name] = preferences[name]
        draft.restoreSession = readerController.restoreEnabled
        draft.language = preferences.languageChoice
        draft.readingColors = preferences.readingColors
        draft.ownPaper = preferences.ownPaper
        draft.ownInk = preferences.ownInk
        draft.trustedSites = preferences.trustedSites.slice()
        draft.colorNames = Object.assign({}, preferences.colorNames)
        draft.historyCleared = false
        draft.hasHistory = preferences.hasHistory()
        restored = false
    }
    // The usual settings on every page. What the reader wrote (names, sites) and the language stay.
    property bool restored: false
    function restoreDefaults() {
        const usual = preferences.defaults()
        for (const name of plain.concat(["readingColors", "ownPaper", "ownInk"]))
            if (!name.startsWith("identity")) draft[name] = usual[name]
        draft.restoreSession = true
        restored = true
    }
    function namesDiffer(one, other) {
        return Object.keys(Object.assign({}, one, other)).some(color => (one[color] || "").trim() !== (other[color] || ""))
    }
    readonly property bool dirty: plain.some(name => draft[name] !== preferences[name])
        || draft.restoreSession !== readerController.restoreEnabled
        || draft.language !== preferences.languageChoice
        || draft.readingColors !== preferences.readingColors
        || !Qt.colorEqual(draft.ownPaper, preferences.ownPaper) || !Qt.colorEqual(draft.ownInk, preferences.ownInk)
        || draft.trustedSites.length !== preferences.trustedSites.length
        || namesDiffer(draft.colorNames, preferences.colorNames)
    function apply() {
        for (const name of plain) preferences[name] = draft[name]
        readerController.restoreEnabled = draft.restoreSession
        preferences.setOwnColors(draft.ownPaper, draft.ownInk)
        preferences.readingColors = draft.readingColors
        preferences.trustedSites = draft.trustedSites
        preferences.colorNames = draft.colorNames
        preferences.language = draft.language   // last: the window redraws in the new language
        load()
    }

    function openPage(name) {
        // Without a name it opens where the reader was.
        if (categories.some(c => c.id === name)) page = name
        load()
        searchField.text = ""
        atlasSystem.refresh()
        // First time: centred on the main window. After that it comes back
        // where the reader left it, as long as that is still on a screen.
        if (!placed && transientParent) {
            x = transientParent.x + Math.round((transientParent.width - width) / 2)
            y = transientParent.y + Math.round((transientParent.height - height) / 2)
            placed = true
        }
        show()
        raise()
        requestActivate()
        categoryList.forceActiveFocus()
    }
    function cancel() { close() }      // staged changes are dropped; the next open reloads
    function accept() { apply(); close() }

    // Escape first empties the search field, then closes, as in Windows Settings.
    Shortcut {
        sequence: "Esc"
        enabled: atlasAccessibility.keyboardWindow === win
        onActivated: if (searchField.activeFocus && searchField.text.length > 0) searchField.clear(); else win.cancel()
    }
    Shortcut { sequences: [StandardKey.Find]; enabled: atlasAccessibility.keyboardWindow === win; onActivated: { searchField.forceActiveFocus(); searchField.selectAll() } }

    // ---------------------------------------------------------------- layout
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // Enter presses OK unless a button or a list has the focus.
        Keys.onReturnPressed: win.accept()
        Keys.onEnterPressed: win.accept()

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // categories
            Rectangle {
                Layout.preferredWidth: 200
                Layout.fillHeight: true
                color: Theme.raised
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.md
                    spacing: Theme.sm
                    AtlasSearchField {
                        id: searchField
                        Layout.fillWidth: true
                        placeholderText: I18n.t("prefs.findSetting")
                        Accessible.name: I18n.t("prefs.findSetting")
                        Accessible.description: "Ctrl+F"
                        Keys.onDownPressed: categoryList.forceActiveFocus()
                        onTextChanged: if (win.shownCategories.length > 0
                                           && !win.shownCategories.some(c => c.id === win.page)) win.page = win.shownCategories[0].id
                    }
                    ListView {
                        id: categoryList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 1
                        boundsBehavior: Flickable.StopAtBounds
                        model: win.shownCategories
                        readonly property int chosen: win.shownCategories.findIndex(c => c.id === win.page)
                        onChosenChanged: currentIndex = chosen
                        onModelChanged: currentIndex = chosen
                        Accessible.role: Accessible.List
                        Accessible.name: I18n.t("prefs.categories")
                        // The focus ring shows once the keyboard is used here, as in Windows.
                        property bool keyboardUsed: false
                        // Not left to the list: it goes to its first row whenever the pages are named anew.
                        Keys.onPressed: (event) => {
                            keyboardUsed = true
                            const last = win.shownCategories.length - 1
                            const to = event.key === Qt.Key_Up ? chosen - 1 : event.key === Qt.Key_Down ? chosen + 1
                                     : event.key === Qt.Key_Home ? 0 : event.key === Qt.Key_End ? last : -1
                            event.accepted = last >= 0 && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End].includes(event.key)
                            if (event.accepted) win.page = win.shownCategories[Math.max(0, Math.min(last, to))].id
                        }
                        delegate: ItemDelegate {
                            id: cat
                            required property var modelData
                            required property int index
                            readonly property bool selected: win.page === modelData.id
                            width: ListView.view.width
                            height: Theme.menuRowMinimum + Theme.scriptExtra
                            padding: 0
                            text: I18n.t(modelData.key)
                            focusPolicy: Qt.NoFocus
                            hoverEnabled: true
                            onClicked: { win.page = modelData.id; categoryList.keyboardUsed = false; categoryList.forceActiveFocus() }
                            Accessible.role: Accessible.ListItem
                            Accessible.name: text
                            Accessible.selected: selected
                            background: Rectangle {
                                radius: Theme.radiusSmall
                                color: cat.selected ? Theme.selectedRow : cat.down ? Theme.pressed : cat.hovered ? Theme.hover : "transparent"
                                border.width: Theme.markWidth(ringed, cat.selected, cat.hovered)
                                border.color: Theme.markColor(ringed)
                                readonly property bool ringed: cat.selected && categoryList.activeFocus && categoryList.keyboardUsed
                            }
                            contentItem: Text {
                                leftPadding: 8
                                rightPadding: 8
                                text: cat.text
                                color: cat.selected ? Theme.inkStrong : Theme.ink
                                font.family: I18n.uiFamily
                                font.pixelSize: cat.font.pixelSize
                                horizontalAlignment: Text.AlignLeft
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }
                        }
                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: Theme.md
                            width: parent.width - Theme.md * 2
                            visible: categoryList.count === 0
                            text: I18n.t("prefs.noMatch")
                            color: Theme.muted
                            wrapMode: Text.WordWrap
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }

            // the selected page
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: Theme.md
                Layout.rightMargin: Theme.md // the left side in Arabic and Urdu
                color: Theme.raised
                border.width: 1
                border.color: Theme.line
                AtlasScrollView {
                    id: pageScroll
                    anchors.fill: parent
                    anchors.margins: 1

                    ColumnLayout {
                        width: pageScroll.availableWidth
                        spacing: 0

                        StackLayout {
                            id: pages
                            Layout.fillWidth: true
                            Layout.margins: Math.max(Theme.md, Theme.scrollBar)
                            Layout.preferredHeight: itemAt(currentIndex)?.implicitHeight ?? 0 // of this page, not of the longest one
                            Accessible.role: Accessible.PageTab
                            Accessible.name: win.pageTitle
                            onCurrentIndexChanged: pageScroll.contentItem.contentY = 0
                            // What was looked for has a quiet fill behind it, and comes into view.
                            Repeater {
                                parent: pageScroll
                                model: searchField.text.trim().length > 1 ? win.found(win.page, I18n.fold(searchField.text.trim())) : []
                                onItemAdded: (index, mark) => { if (index === 0) Qt.callLater(() => { if (mark) pageScroll.reveal(mark) }) }
                                delegate: Rectangle {
                                    required property Item modelData
                                    parent: modelData
                                    anchors.fill: parent
                                    anchors.margins: -2
                                    z: -1
                                    radius: Theme.radiusSmall
                                    color: Theme.selectedRow
                                    Accessible.ignored: true
                                }
                            }
                            currentIndex: win.pageIds.indexOf(win.page)
                            // General
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.startup")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.restoreSession")
                                        checked: draft.restoreSession
                                        onToggled: draft.restoreSession = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.welcomeAgain")
                                        checked: draft.welcomeAgain
                                        onToggled: draft.welcomeAgain = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.messages")
                                    AtlasButton {
                                        text: I18n.t("prefs.askAgain")
                                        enabled: win.questions.some(name => !draft[name])
                                        onClicked: win.questions.forEach(name => draft[name] = true)
                                    }
                                    SettingsHint { text: I18n.t("prefs.askAgainHint") }
                                }
                                SettingsGroup {
                                    visible: atlasSystem.supported
                                    title: I18n.t("defaultApp.group")
                                    DefaultReaderCard { Layout.fillWidth: true }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.interface")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.touchMode")
                                        checked: draft.touchMode
                                        onToggled: draft.touchMode = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.singleKeys")
                                        checked: draft.singleKeys
                                        onToggled: draft.singleKeys = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.singleKeysHint") }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.scrollLock")
                                        checked: draft.scrollLock
                                        onToggled: draft.scrollLock = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.tools")
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.handSelectsText")
                                        checked: draft.handSelectsText
                                        onToggled: draft.handSelectsText = checked
                                    }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.textBar")
                                        checked: draft.textBar
                                        onToggled: draft.textBar = checked
                                    }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.webAddresses")
                                        checked: draft.webAddresses
                                        onToggled: draft.webAddresses = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.tabBar")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.recentTabOrder")
                                        checked: draft.recentTabOrder
                                        onToggled: draft.recentTabOrder = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.wheelSwitchesTabs")
                                        checked: draft.wheelSwitchesTabs
                                        onToggled: draft.wheelSwitchesTabs = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.doubleClickClosesTab")
                                        checked: draft.doubleClickClosesTab
                                        onToggled: draft.doubleClickClosesTab = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.askBeforeCloseAll")
                                        checked: draft.askBeforeCloseAll
                                        onToggled: draft.askBeforeCloseAll = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.snapshot")
                                    Repeater {
                                        model: [150, 300, 600]
                                        delegate: AtlasRadioButton {
                                            required property int modelData
                                            text: I18n.t("prefs.dpi", modelData)
                                            checked: draft.snapshotDpi === modelData
                                            onClicked: draft.snapshotDpi = modelData
                                        }
                                    }
                                }
                            }

                            // Documents
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.openSetting")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.rememberPosition")
                                        checked: draft.rememberPosition
                                        onToggled: draft.rememberPosition = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.rememberPositionHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.saveSetting")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.askBeforeSave")
                                        checked: draft.askBeforeSave
                                        onToggled: draft.askBeforeSave = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.askBeforeClose")
                                        checked: draft.askBeforeClose
                                        onToggled: draft.askBeforeClose = checked
                                    }
                                }
                            }

                            // History
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.recentFiles")
                                    RowLayout {
                                        spacing: Theme.sm
                                        Label { text: I18n.t("prefs.recentLimit"); color: Theme.ink }
                                        AtlasComboBox {
                                            Layout.preferredWidth: 80
                                            name: I18n.t("prefs.recentLimit")
                                            model: [0, 10, 20, 50, 100].map(count => ({ value: count, label: count === 0 ? I18n.t("prefs.none") : count.toLocaleString(I18n.locale, "f", 0) }))
                                            value: draft.recentLimit
                                            onChosen: (count) => draft.recentLimit = count
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.historyHint", preferences.recentFiles.length) }
                                    AtlasButton {
                                        text: I18n.t("prefs.clearHistory")
                                        enabled: draft.hasHistory
                                        onClicked: clearQuestion.open()
                                    }
                                    SettingsHint {
                                        id: clearedHint
                                        visible: draft.historyCleared
                                        text: I18n.t("prefs.historyCleared")
                                        onVisibleChanged: if (visible) Accessible.announce(text)
                                    }
                                }
                            }

                            // Languages
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.languageGroup")
                                    AtlasRadioButton {
                                        text: I18n.t("prefs.languageSystem", I18n.languages.find(l => l.code === preferences.windowsLanguage).name)
                                        checked: draft.language === "system"
                                        onClicked: draft.language = "system"
                                    }
                                    Repeater {
                                        model: I18n.languages
                                        delegate: AtlasRadioButton {
                                            required property var modelData
                                            text: modelData.name
                                            font.family: modelData.code === "ur" ? I18n.urduFamily : modelData.code === "ar" ? I18n.arabicFamily : I18n.systemFamily
                                            checked: draft.language === modelData.code
                                            onClicked: draft.language = modelData.code
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.languageHint") }
                                }
                            }

                            // Page Display
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.openingPanel")
                                    AtlasComboBox {
                                        Layout.preferredWidth: 220
                                        name: I18n.t("prefs.openingPanel")
                                        model: ["prefs.openingPanel.same", "prefs.openingPanel.none", "panel.bookmarks", "panel.pages", "panel.comments"].map((key, value) => ({ value, label: I18n.t(key) }))
                                        value: draft.openingPanel
                                        onChosen: (panel) => draft.openingPanel = panel
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.defaultLayout")
                                    Repeater {
                                        model: ["cmd.singlePage", "cmd.continuous", "cmd.facing", "cmd.continuousFacing", "prefs.layoutByShape"]
                                        delegate: AtlasRadioButton {
                                            required property int index
                                            required property var modelData
                                            text: I18n.t(modelData)
                                            checked: draft.defaultPageDisplay === index
                                            onClicked: draft.defaultPageDisplay = index
                                        }
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.defaultZoom")
                                    Repeater {
                                        model: ["zoom.fitWidth", "zoom.fitPage", "zoom.actualSize", "zoom.fitHeight"]
                                        delegate: AtlasRadioButton {
                                            required property int index
                                            required property var modelData
                                            text: I18n.t(modelData)
                                            checked: draft.defaultZoom === index
                                            onClicked: draft.defaultZoom = index
                                        }
                                    }
                                    RowLayout {
                                        spacing: Theme.sm
                                        AtlasRadioButton {
                                            text: I18n.t("prefs.zoomPercent")
                                            checked: draft.defaultZoom === 4
                                            onClicked: draft.defaultZoom = 4
                                        }
                                        AtlasTextField {
                                            Layout.preferredWidth: 72
                                            enabled: draft.defaultZoom === 4
                                            horizontalAlignment: Text.AlignRight
                                            inputMethodHints: Qt.ImhFormattedNumbersOnly
                                            text: draft.defaultZoomPercent
                                            Accessible.name: I18n.t("prefs.zoomPercent")
                                            Accessible.description: I18n.t("zoom.range")
                                            onTextEdited: {
                                                const percent = I18n.number(text)
                                                wrong = !(percent >= 5 && percent <= 6400)
                                                if (!wrong) draft.defaultZoomPercent = Math.round(percent)
                                            }
                                        }
                                        Label { text: "%"; color: Theme.ink }
                                    }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.keepZoom")
                                        checked: draft.keepZoom
                                        onToggled: draft.keepZoom = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.keepZoomHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.readingDirection")
                                    Repeater {
                                        model: ["prefs.readingDirection.ltr", "prefs.readingDirection.rtl"]
                                        delegate: AtlasRadioButton {
                                            required property int index
                                            required property var modelData
                                            text: I18n.t(modelData)
                                            checked: draft.defaultReadingDirection === index
                                            onClicked: draft.defaultReadingDirection = index
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.readingDirectionHint") }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.bookView")
                                        checked: draft.bookView
                                        onToggled: draft.bookView = checked
                                    }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("prefs.printedNumbers")
                                        checked: draft.printedNumbers
                                        onToggled: draft.printedNumbers = checked
                                    }
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("cmd.pageGaps")
                                        checked: draft.pageGaps
                                        onToggled: draft.pageGaps = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.defaultsHint") }
                                }
                            }

                            // Search
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.searchOptions")
                                    AtlasCheckBox {
                                        text: I18n.t("find.wholeWords")
                                        checked: draft.searchWholeWords
                                        onToggled: draft.searchWholeWords = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("find.matchCase")
                                        checked: draft.searchMatchCase
                                        onToggled: draft.searchMatchCase = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("find.diacritics")
                                        checked: draft.searchDiacritics
                                        onToggled: draft.searchDiacritics = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.search.arabicHint") }
                                }
                            }

                            // Skins
                            SettingsPage {
                                SkinsPanel { Layout.fillWidth: true; target: draft }
                            }

                            // Accessibility
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.keyboard")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.textCursor")
                                        checked: draft.textCursor
                                        onToggled: draft.textCursor = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.readingColorsGroup")
                                    Repeater {
                                        model: Theme.readingChoices
                                        delegate: AtlasRadioButton {
                                            required property int modelData
                                            text: I18n.t("view.colors." + modelData)
                                            checked: draft.readingColors === modelData
                                            onClicked: draft.readingColors = modelData
                                        }
                                    }
                                    RowLayout {
                                        Layout.leftMargin: Theme.xl
                                        spacing: Theme.sm
                                        enabled: draft.readingColors === 5
                                        Repeater {
                                            model: ["ownPaper", "ownInk"]
                                            delegate: AtlasButton {
                                                required property string modelData
                                                text: I18n.t("prefs." + modelData)
                                                Accessible.description: draft[modelData].toString()
                                                onClicked: {
                                                    ownColorDialog.part = modelData
                                                    ownColorDialog.selectedColor = draft[modelData]
                                                    ownColorDialog.open()
                                                }
                                            }
                                        }
                                        Rectangle { // how the two look together
                                            visible: draft.readingColors === 5
                                            implicitWidth: sample.implicitWidth + Theme.lg * 2
                                            implicitHeight: Theme.controlHeight
                                            color: draft.ownPaper
                                            Text {
                                                id: sample
                                                anchors.centerIn: parent
                                                text: I18n.t("prefs.sampleText")
                                                color: draft.ownInk
                                                font.family: I18n.uiFamily
                                                font.pixelSize: win.font.pixelSize
                                            }
                                        }
                                    }
                                    ColorDialog {
                                        id: ownColorDialog
                                        property string part
                                        title: part.length > 0 ? I18n.t("prefs." + part) : ""
                                        onAccepted: draft[part] = selectedColor
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.contrastPages")
                                        checked: draft.contrastPages
                                        onToggled: draft.contrastPages = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.readingColorsHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("cmd.readingRuler")
                                    AtlasCheckBox {
                                        Layout.fillWidth: true
                                        text: I18n.t("help.readingRuler")
                                        checked: draft.readingRuler
                                        onToggled: draft.readingRuler = checked
                                    }
                                }
                            }

                            // Identity (Foxit: Preferences → Identity)
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.identity")
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        columnSpacing: Theme.md
                                        rowSpacing: Theme.sm
                                        Label { text: I18n.t("prefs.identity.name"); color: Theme.ink }
                                        AtlasTextField {
                                            Layout.fillWidth: true
                                            Layout.maximumWidth: 420
                                            maximumLength: 256
                                            text: draft.identityName
                                            onTextEdited: draft.identityName = text
                                            placeholderText: I18n.isolate(preferences.systemUserName)
                                            Accessible.name: I18n.t("prefs.identity.name")
                                            font.family: I18n.contentFamily(text) || I18n.uiFamily
                                        }
                                        Label { text: I18n.t("prefs.identity.organization"); color: Theme.ink }
                                        AtlasTextField {
                                            Layout.fillWidth: true
                                            Layout.maximumWidth: 420
                                            maximumLength: 256
                                            text: draft.identityOrganization
                                            onTextEdited: draft.identityOrganization = text
                                            Accessible.name: I18n.t("prefs.identity.organization")
                                            font.family: I18n.contentFamily(text) || I18n.uiFamily
                                        }
                                        Label { text: I18n.t("prefs.identity.email"); color: Theme.ink }
                                        AtlasTextField {
                                            Layout.fillWidth: true
                                            Layout.maximumWidth: 420
                                            maximumLength: 256
                                            text: draft.identityEmail
                                            onTextEdited: draft.identityEmail = text
                                            inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                                            horizontalAlignment: TextInput.AlignLeft
                                            LayoutMirroring.enabled: false   // an address reads left to right
                                            Accessible.name: I18n.t("prefs.identity.email")
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.identity.hint") }
                                }
                            }

                            // Security
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.security")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.security.recheck")
                                        checked: draft.recheckOnReturn
                                        onToggled: draft.recheckOnReturn = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.security.showStatus")
                                        checked: draft.showDocumentStatus
                                        onToggled: draft.showDocumentStatus = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.security.hint") }
                                }
                                SettingsGroup { // Foxit: Preferences → Trust Manager
                                    title: I18n.t("prefs.webLinks")
                                    SettingsHint { text: I18n.t(draft.trustedSites.length > 0 ? "prefs.webLinks.trusted" : "prefs.webLinks.asks") }
                                    Repeater {
                                        model: draft.trustedSites
                                        delegate: RowLayout {
                                            id: siteRow
                                            required property string modelData
                                            Layout.fillWidth: true
                                            spacing: Theme.sm
                                            Label {
                                                Layout.fillWidth: true
                                                elide: Text.ElideMiddle
                                                horizontalAlignment: Text.AlignLeft
                                                color: Theme.ink
                                                text: I18n.ltr(siteRow.modelData)
                                            }
                                            AtlasButton {
                                                text: I18n.t("prefs.webLinks.remove")
                                                Accessible.name: I18n.t("prefs.webLinks.removeSite", siteRow.modelData)
                                                onClicked: draft.trustedSites = draft.trustedSites.filter(site => site !== siteRow.modelData)
                                            }
                                        }
                                    }
                                }
                            }

                            // Updates (Foxit: Preferences → Updater)
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.updates")
                                    UpdateChoices { Layout.fillWidth: true; target: draft }
                                    RowLayout {
                                        Layout.topMargin: Theme.sm
                                        spacing: Theme.md
                                        AtlasButton {
                                            text: I18n.t("updates.check")
                                            onClicked: win.checkUpdatesRequested()
                                        }
                                        Label {
                                            color: Theme.muted
                                            text: isNaN(preferences.lastUpdateCheck.getTime())
                                                  ? I18n.t("updates.notChecked")
                                                  : I18n.t("updates.lastChecked", preferences.lastUpdateCheck.toLocaleString(I18n.locale, Locale.ShortFormat))
                                        }
                                    }
                                }
                            }

                            // Commenting
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.commenting.tools")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.keepTool")
                                        checked: draft.keepTool
                                        onToggled: draft.keepTool = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.commenting.keepToolHint") }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.tidyShapes")
                                        checked: draft.tidyShapes
                                        onToggled: draft.tidyShapes = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.commenting.tidyShapesHint") }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.inkChooses")
                                        checked: draft.inkChooses
                                        onToggled: draft.inkChooses = checked
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.commenting.notes")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.wordsInNote")
                                        checked: draft.wordsInNote
                                        onToggled: draft.wordsInNote = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.openNewNotes")
                                        checked: draft.openNewNotes
                                        onToggled: draft.openNewNotes = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.noteSigns")
                                        checked: draft.noteSigns
                                        onToggled: draft.noteSigns = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.notesFollow")
                                        checked: draft.notesFollow
                                        onToggled: draft.notesFollow = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.commenting.bar")
                                        checked: draft.commentBar
                                        onToggled: draft.commentBar = checked
                                    }
                                    RowLayout {
                                        spacing: Theme.md
                                        Label { text: I18n.t("prefs.commenting.noteFont"); color: Theme.ink }
                                        AtlasComboBox {
                                            implicitWidth: 200
                                            name: I18n.t("prefs.commenting.noteFont")
                                            model: CommentTools.fonts
                                            value: draft.noteFont
                                            onChosen: (family) => draft.noteFont = family
                                        }
                                    }
                                    RowLayout {
                                        spacing: Theme.md
                                        Label { text: I18n.t("prefs.commenting.noteTextSize"); color: Theme.ink }
                                        AtlasComboBox {
                                            implicitWidth: 150
                                            name: I18n.t("prefs.commenting.noteTextSize")
                                            model: [[12, "small"], [14, "normal"], [17, "large"], [22, "larger"]].map(s => ({ value: s[0], label: I18n.t("prefs.textSize." + s[1]) }))
                                            value: draft.noteTextSize
                                            onChosen: (size) => draft.noteTextSize = size
                                        }
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.commenting.colorNames")
                                    GridLayout {
                                        Layout.fillWidth: true
                                        Layout.maximumWidth: 480
                                        columns: 2
                                        columnSpacing: Theme.lg
                                        rowSpacing: Theme.xs
                                        Repeater {
                                            // The ten of the tools, then others that were given a name in the Comments panel.
                                            model: CommentTools.colors.map(c => c.value)
                                                   .concat(Object.keys(preferences.colorNames).filter(c => !CommentTools.colors.some(known => known.value === c)))
                                            delegate: RowLayout {
                                                id: colorRow
                                                required property string modelData
                                                Layout.fillWidth: true
                                                Layout.preferredWidth: 1   // both columns alike
                                                spacing: Theme.sm
                                                Rectangle {
                                                    implicitWidth: 16; implicitHeight: 16; radius: Theme.radiusSmall
                                                    color: colorRow.modelData
                                                    border.width: 1
                                                    border.color: Theme.controlBorder
                                                }
                                                AtlasTextField {
                                                    Layout.fillWidth: true
                                                    maximumLength: 40
                                                    text: draft.colorNames[colorRow.modelData] || ""
                                                    onTextEdited: draft.colorNames = Object.assign({}, draft.colorNames, { [colorRow.modelData]: text })
                                                    placeholderText: CommentTools.usualColorName(colorRow.modelData)
                                                    Accessible.name: CommentTools.usualColorName(colorRow.modelData)
                                                    font.family: I18n.contentFamily(text) || I18n.uiFamily
                                                }
                                            }
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.commenting.colorNamesHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.commenting.join")
                                    Repeater {
                                        model: [0, 1, 2, 5]
                                        delegate: AtlasRadioButton {
                                            required property int modelData
                                            text: I18n.t("prefs.commenting.join." + modelData)
                                            checked: draft.joinStrokesMs === modelData * 1000
                                            onClicked: draft.joinStrokesMs = modelData * 1000
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.commenting.joinHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.commenting.eraser")
                                    AtlasCheckBox {
                                        text: I18n.t("comment.eraserPartial")
                                        checked: draft.eraserPartial
                                        onToggled: draft.eraserPartial = checked
                                    }
                                }
                            }

                            // Tablet
                            SettingsPage {
                                SettingsGroup {
                                    title: I18n.t("prefs.tablet.pen")
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.tablet.pressure")
                                        checked: draft.penPressure
                                        onToggled: draft.penPressure = checked
                                    }
                                    AtlasCheckBox {
                                        text: I18n.t("prefs.tablet.steady")
                                        checked: draft.steadyPen
                                        onToggled: draft.steadyPen = checked
                                    }
                                    SettingsHint { text: I18n.t("prefs.tablet.steadyHint") }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.tablet.response")
                                    enabled: draft.penPressure
                                    Repeater {
                                        model: 3
                                        delegate: AtlasRadioButton {
                                            required property int index
                                            text: I18n.t("prefs.tablet.response." + index)
                                            checked: draft.pressureResponse === index
                                            onClicked: draft.pressureResponse = index
                                        }
                                    }
                                }
                                SettingsGroup {
                                    title: I18n.t("prefs.tablet.button")
                                    Repeater {
                                        model: ["prefs.tablet.button.menu", "comment.eraser", "comment.lasso"]
                                        delegate: AtlasRadioButton {
                                            required property int index
                                            required property string modelData
                                            text: I18n.t(modelData)
                                            checked: draft.penButton === index
                                            onClicked: draft.penButton = index
                                        }
                                    }
                                    SettingsHint { text: I18n.t("prefs.tablet.buttonHint") }
                                }
                            }
                        }
                    }
                }
            }
        }

        // OK / Cancel / Apply (Windows order)
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.md
            spacing: Theme.sm
            AtlasButton {
                text: I18n.t("prefs.restoreDefaults")
                onClicked: { win.restoreDefaults(); Accessible.announce(I18n.t("prefs.defaultsHint")) }
            }
            SettingsHint { text: win.restored ? I18n.t("prefs.defaultsHint") : "" }
            AtlasButton {
                kind: "primary"
                text: I18n.t("prefs.ok")
                onClicked: win.accept()
            }
            AtlasButton {
                text: I18n.t("prefs.cancel")
                onClicked: win.cancel()
            }
            AtlasButton {
                text: I18n.t("prefs.apply")
                enabled: win.dirty
                onClicked: win.apply()
            }
        }
    }

    // ---- local building blocks
    MessageWindow {
        id: clearQuestion
        transientParent: win
        title: I18n.t("prefs.clearHistory")
        text: I18n.t("prefs.clearHistoryAsk")
        warning: true
        onOpened: keepHistory.forceActiveFocus(Qt.TabFocusReason)
        AtlasButton {
            text: I18n.t("prefs.clearHistory")
            onClicked: {
                clearQuestion.close()
                preferences.clearHistory()
                readerController.forgetClosed()
                draft.hasHistory = false
                draft.historyCleared = true
            }
        }
        AtlasButton { id: keepHistory; kind: "primary"; text: I18n.t("prefs.cancel"); onClicked: clearQuestion.close() }
    }

    component SettingsPage: ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.md
    }
    component SettingsGroup: FieldGroup {}
    component SettingsHint: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        color: Theme.muted
        wrapMode: Text.WordWrap
    }
}
