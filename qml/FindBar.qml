import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Find bar (Foxit Find, Ctrl+F; N4.5): floats at the top trailing corner of
// the document. Enter / F3 next, Shift+Enter / Shift+F3 previous, Esc closes.
// Options (Whole words only, Case-Sensitive) are shared with the Search panel.
TipSurface {
    id: bar

    required property var view          // ReaderViewport
    signal advancedRequested()

    function open(text) {
        visible = true
        if (text && text.length > 0) field.text = text
        field.forceActiveFocus()
        field.selectAll()
    }
    // All or any of the words is asked for in the Search panel; here it is the phrase.
    readonly property int flags: preferences.searchFlags & 7
    function run() {
        typing.stop()
        if (field.text.trim().length === 0) { view.clearSearch(); return }
        preferences.addRecentSearch(field.text)
        if (field.text.trim() !== view.searchQuery || view.searchFlags !== flags || !view.searchHits.length && !view.searching)
            view.find(field.text, flags)
        else
            view.findNext()
    }
    // F3 with nothing found on the page: the last words again, or the bar to write some.
    function again() {
        open(field.text.trim() || (preferences.recentSearches[0] || ""))
        if (field.text.trim().length > 0) { run(); view.forceActiveFocus() }
    }
    // F3, Shift+F3 and the arrows. New words in the field are looked for first.
    function step(forward) {
        if (forward || field.text.trim() !== view.searchQuery) run()
        else view.findPrevious()
    }
    function close() {
        visible = false
        typing.stop()
        view.clearSearch()
        view.forceActiveFocus()
    }

    visible: false
    width: Math.min(row.implicitWidth + 12, parent.width - 2 * Theme.scrollBar)   // the field gives way beside a wide panel
    height: Theme.toolButton + 10
    Accessible.role: Accessible.ToolBar
    Accessible.name: I18n.t("find.title")

    // Re-run when the options change.
    Connections {
        target: preferences
        function onSearchOptionsChanged() {
            if (bar.visible && field.text.trim().length > 0)
                bar.view.find(field.text, bar.flags)
        }
    }

    // Results come while the words are typed. One letter would find most of the book.
    Timer {
        id: typing
        interval: 250
        onTriggered: {
            if (field.text.trim().length >= 2) bar.view.findTyped(field.text, bar.flags)
            else if (bar.view.searchQuery.length > 0) bar.view.clearSearch()
        }
    }

    RowLayout {
        id: row
        anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
        spacing: 2

        AtlasSearchField {
            id: field
            escClears: false
            Layout.preferredWidth: 220
            Layout.minimumWidth: 60
            Layout.fillWidth: true
            implicitHeight: Theme.toolButton + 2
            placeholderText: I18n.t("find.placeholder")
            selectByMouse: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("find.title")
            Accessible.description: "Ctrl+F"
            earlier: preferences.recentSearches
            onTextEdited: typing.restart()
            onEarlierChosen: bar.run()
            onAccepted: bar.run()
            onCleared: bar.view.clearSearch()
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ShiftModifier)) {
                    bar.step(false); event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    bar.close(); event.accepted = true
                }
            }
        }
        Label {
            Layout.minimumWidth: 64
            horizontalAlignment: Text.AlignHCenter
            color: bar.view.searchQuery.length > 0 && !bar.view.searching && bar.view.searchHits.length === 0 ? Theme.danger : Theme.muted
            font.pixelSize: Theme.fontCaption
            text: bar.view.searchQuery.length === 0 ? ""
                : bar.view.searching && bar.view.searchHits.length === 0 ? I18n.t("find.searching")
                : bar.view.searchHits.length === 0 ? I18n.t("find.noResults")
                : I18n.t("find.count", bar.view.searchIndex + 1, bar.view.searchHits.length)
            onTextChanged: (text) => { if (bar.visible && text.length > 0 && !bar.view.searching) Accessible.announce(text, Accessible.Polite) }
        }
        AtlasToolButton {
            iconName: "arrow_up"
            text: I18n.t("find.previous")
            shortcutHint: "Shift+F3"
            enabled: field.text.trim().length > 0
            onClicked: bar.step(false)
        }
        AtlasToolButton {
            iconName: "arrow_down"
            text: I18n.t("find.next")
            shortcutHint: "F3"
            enabled: field.text.trim().length > 0
            onClicked: bar.run()
        }
        AtlasToolButton {
            id: optionsButton
            iconName: "options"
            text: I18n.t("find.options")
            onClicked: optionsMenu.popup(optionsButton, 0, optionsButton.height)
            AtlasMenu {
                id: optionsMenu
                AtlasMenuItem {
                    text: I18n.t("find.wholeWords")
                    choice: true
                    on: preferences.searchWholeWords
                    onTriggered: preferences.searchWholeWords = !preferences.searchWholeWords
                }
                AtlasMenuItem {
                    text: I18n.t("find.matchCase")
                    choice: true
                    on: preferences.searchMatchCase
                    onTriggered: preferences.searchMatchCase = !preferences.searchMatchCase
                }
                AtlasMenuItem {
                    text: I18n.t("find.diacritics")
                    choice: true
                    on: preferences.searchDiacritics
                    onTriggered: preferences.searchDiacritics = !preferences.searchDiacritics
                }
                AtlasMenuSeparator {}
                AtlasMenuItem {
                    text: I18n.t("find.highlightAll")
                    choice: true
                    on: preferences.searchHighlightAll
                    onTriggered: preferences.searchHighlightAll = !preferences.searchHighlightAll
                }
                AtlasMenuSeparator {}
                AtlasMenuItem { text: I18n.t("find.advanced") + "\tCtrl+Shift+F"; onTriggered: bar.advancedRequested() }
            }
        }
        AtlasToolButton {
            iconName: "dismiss"
            text: I18n.t("action.close")
            shortcutHint: "Esc"
            onClicked: bar.close()
        }
    }
}
