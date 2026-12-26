import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts
import Atlas.Reader

// Reader dialogs (N4.5): Zoom To (Ctrl+M), Word Count, the confirmation shown before a
// document link opens a web page, and the short messages. Shared by every tab.
Item {
    id: dialogs
    anchors.fill: parent

    property var view: null

    function openZoomTo(v) {
        view = v
        zoomDialogLater.get().ask()
    }
    function openWordCount(v) {
        view = v
        wordDialogLater.get().words = -1
        wordDialogLater.get().open()
        v.requestWordCount()
    }
    function confirmLink(url) {
        if (preferences.trustsLink(url) && readerController.openExternalLink(url)) return
        linkDialogLater.get().ask(url)
    }
    function askUnstored(tab) {
        if (unstoredDialogLater.get().tabs.indexOf(tab) < 0) unstoredDialogLater.get().tabs = unstoredDialogLater.get().tabs.concat([tab])
        unstoredDialogLater.get().open()
    }
    function askSave(tab) {
        if (saveQuestionLater.get().tabs.indexOf(tab) < 0) saveQuestionLater.get().tabs = saveQuestionLater.get().tabs.concat([tab])
        saveQuestionLater.get().open()
    }
    // A tab that closed while a question about it was open: nothing is left to answer.
    function forget(tab) {
        for (const question of [unstoredDialogLater.item, saveQuestionLater.item]) {
            if (question === null || question.tabs.indexOf(tab) < 0) continue
            question.tabs = question.tabs.filter(one => one !== tab)
            if (question.tabs.length > 0) continue
            question.answered = true
            question.close()
        }
        if (revertQuestionLater.item && revertQuestionLater.item.tab === tab) revertQuestionLater.item.close()
    }
    // Several books: every tab, or (leaving) Atlas itself.
    function askCloseAll(leaving) {
        closeAllQuestionLater.get().leaving = leaving
        closeAllQuestionLater.get().tabs = readerController.rowCount()
        closeAllQuestionLater.get().open()
    }
    signal closeAllAgreed(bool leaving)
    function showToast(text, button, action) { notices.say(text, button, action) } // a button is optional
    // Why something did not happen, and what to do. It stays until it is closed.
    function showProblem(text) { notices.report(text) }
    readonly property alias notices: notices

    Connections {
        target: dialogs.view
        ignoreUnknownSignals: true
        function onWordCountReady(pages, counts) {
            wordDialogLater.get().counts = counts
            wordDialogLater.get().pages = pages
            wordDialogLater.get().words = counts.book.words
        }
    }

    // ---- Zoom To (Foxit: View → Zoom → Zoom To…)
    Later {
        id: zoomDialogLater
        DialogWindow {
            id: zoomDialog
            title: I18n.t("zoom.zoomTo")
            bodyWidth: 260
            property int fit: ReaderViewport.None // or the percent in the field
            function ask() {
                zoomField.text = String(Math.round(dialogs.view.zoom * 100))
                fit = dialogs.view.fitMode
                open()
                zoomField.forceActiveFocus()
                zoomField.selectAll()
            }
            onClosed: if (dialogs.view) dialogs.view.forceActiveFocus()
            function apply() {
                const value = I18n.number(zoomField.text)
                if (fit !== ReaderViewport.None) {
                    if (dialogs.view) dialogs.view.fitMode = fit
                    close()
                    return
                }
                if (!(value >= 5 && value <= 6400)) { zoomField.wrong = true; zoomField.forceActiveFocus(); return }
                if (dialogs.view) dialogs.view.zoom = value / 100
                close()
            }
            body: ColumnLayout {
                Accessible.role: Accessible.Dialog
                Accessible.name: zoomDialog.title
                spacing: Theme.lg
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    AtlasRadioButton { Layout.fillWidth: true; text: I18n.t("zoom.magnification"); checked: zoomDialog.fit === ReaderViewport.None; onClicked: { zoomDialog.fit = ReaderViewport.None; zoomField.forceActiveFocus(); zoomField.selectAll() } }
                    AtlasTextField {
                        id: zoomField
                        Layout.preferredWidth: 90
                        inputMethodHints: Qt.ImhFormattedNumbersOnly
                        onTextEdited: { wrong = false; zoomDialog.fit = ReaderViewport.None }
                        horizontalAlignment: Text.AlignRight
                        Accessible.name: I18n.t("zoom.magnification")
                        onAccepted: zoomDialog.apply()
                    }
                    Label { text: "%"; color: Theme.ink }
                }
                Label {
                    Layout.fillWidth: true
                    visible: zoomField.wrong
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.Wrap
                    color: Theme.danger
                    font.pixelSize: Theme.fontCaption
                    text: I18n.t("zoom.range")
                    onVisibleChanged: if (visible) Accessible.announce(text, Accessible.Polite)
                }
                ColumnLayout {
                    spacing: Theme.xs
                    Repeater {
                        model: [{ key: "zoom.fitPage", fit: ReaderViewport.Page }, { key: "zoom.fitWidth", fit: ReaderViewport.Width }, { key: "zoom.fitHeight", fit: ReaderViewport.Height }]
                        delegate: AtlasRadioButton {
                            required property var modelData
                            text: I18n.t(modelData.key)
                            checked: zoomDialog.fit === modelData.fit
                            onClicked: zoomDialog.fit = modelData.fit
                        }
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: Theme.sm
                    AtlasButton { kind: "primary"; text: I18n.t("prefs.ok"); onClicked: zoomDialog.apply() }
                    AtlasButton { text: I18n.t("prefs.cancel"); onClicked: zoomDialog.close() }
                }
            }
        }
    }

    // ---- Word Count (Foxit: View → Word Count)
    Later {
        id: wordDialogLater
        DialogWindow {
            id: wordDialog
            title: I18n.t("wordCount.title")
            property int words: -1
            property int pages: 0
            property var counts: ({})
            readonly property bool some: counts.selection !== undefined
            function fact(name, key) {
                return { name: I18n.t(name), selection: some ? counts.selection[key] : -1, page: counts.page ? counts.page[key] : -1, book: counts.book ? counts.book[key] : 0 }
            }
            readonly property var facts: [
                { name: I18n.t("wordCount.pages"), selection: -1, page: -1, book: pages },
                fact("wordCount.words", "words"),
                fact("wordCount.characters", "characters"),
                fact("wordCount.withSpaces", "withSpaces"),
                fact("wordCount.lines", "lines")
            ]
            bodyWidth: some ? 460 : 380
            onOpened: closeCount.forceActiveFocus()
            onClosed: if (dialogs.view) dialogs.view.forceActiveFocus()
            component Fact: Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                horizontalAlignment: Text.AlignRight
                color: Theme.ink
            }
            body: ColumnLayout {
                Accessible.role: Accessible.Dialog
                Accessible.name: wordDialog.title
                spacing: Theme.md
                RowLayout {
                    visible: wordDialog.words < 0
                    spacing: Theme.sm
                    AtlasSpinner { Layout.preferredWidth: 20; Layout.preferredHeight: 20; busy: wordDialog.visible && wordDialog.words < 0 }
                    Label { text: I18n.t("wordCount.counting"); color: Theme.ink }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: wordDialog.words >= 0
                    spacing: Theme.sm
                    RowLayout {
                        Fact { Layout.preferredWidth: 2 }
                        Fact { visible: wordDialog.some; text: I18n.t("wordCount.selection") }
                        Fact { text: I18n.t("wordCount.page") }
                        Fact { text: I18n.t("wordCount.book") }
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
                    Repeater {
                        model: wordDialog.facts
                        delegate: RowLayout {
                            id: factRow
                            required property var modelData
                            function shown(number) { return number < 0 ? "" : I18n.isolate(number.toLocaleString(I18n.locale, "f", 0)) }
                            Fact { Layout.preferredWidth: 2; horizontalAlignment: Text.AlignLeft; wrapMode: Text.WordWrap; text: factRow.modelData.name }
                            Fact { visible: wordDialog.some; text: factRow.shown(factRow.modelData.selection) }
                            Fact { text: factRow.shown(factRow.modelData.page) }
                            Fact { text: factRow.shown(factRow.modelData.book) }
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: wordDialog.words === 0
                    horizontalAlignment: Text.AlignLeft
                    text: I18n.t("find.noText")
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                }
                AtlasButton {
                    id: closeCount
                    Layout.topMargin: Theme.xs
                    Layout.alignment: Qt.AlignRight
                    kind: "primary"
                    text: I18n.t("action.close")
                    onClicked: wordDialog.close()
                }
            }
        }
    }

    // ---- external link confirmation (Foxit: Trust Manager asks before a web link opens)
    Later {
        id: linkDialogLater
        MessageWindow {
            id: linkDialog
            property string url: ""
            readonly property bool email: /^mailto:/i.test(url)
            function ask(address) {
                url = address
                trustSite.checked = false
                open()
            }
            title: I18n.t(email ? "link.emailTitle" : "link.title")
            text: I18n.t(email ? "link.emailBody" : "link.body")
            bodyWidth: 460
            onOpened: openLink.forceActiveFocus(Qt.TabFocusReason)
            extra: [AtlasScrollView {
                id: urlScroll
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(urlText.implicitHeight, 72)
                TextEdit { // the whole address, to read or to copy a part of
                    id: urlText
                    width: urlScroll.availableWidth
                    readOnly: true
                    selectByMouse: true
                    text: linkDialog.url.replace(/^mailto:/i, "")
                    color: Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontMenu
                    wrapMode: TextEdit.WrapAnywhere
                    horizontalAlignment: I18n.rtl ? TextEdit.AlignRight : TextEdit.AlignLeft // under the question
                    LayoutMirroring.enabled: false
                    Accessible.name: text
                }
            },
            AtlasCheckBox {
                id: trustSite
                readonly property string site: preferences.siteOf(linkDialog.url)
                Layout.fillWidth: true
                visible: site.length > 0
                text: I18n.t("link.trust", I18n.ltr(site))
            }]
            AtlasButton {
                id: openLink
                kind: "primary"
                text: I18n.t(linkDialog.email ? "link.emailOpen" : "link.open")
                onClicked: {
                    if (!readerController.openExternalLink(linkDialog.url))
                        dialogs.showProblem(I18n.t("link.blocked"))
                    else if (trustSite.visible && trustSite.checked) preferences.trustLink(linkDialog.url)
                    linkDialog.close()
                }
            }
            AtlasButton { text: I18n.t("link.copy"); onClicked: { readerController.copyText(linkDialog.url); linkDialog.close() } }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: linkDialog.close() }
        }
    }

    // ---- changes that could not be stored (a full disk, a locked profile)
    Later {
        id: unstoredDialogLater
        MessageWindow {
            id: unstoredDialog
            property var tabs: []
            property bool answered: false
            // Stored after all: closing goes on by itself.
            readonly property bool settled: tabs.every(tab => !tab || !tab.heldOpen)
            onSettledChanged: if (settled && visible) { answered = true; close() }
            warning: true
            title: I18n.t("unstored.title")
            text: I18n.t("unstored.body")
            onOpened: { answered = false; tryAgain.forceActiveFocus(Qt.TabFocusReason) }
            onClosed: {
                tabs = []
                if (answered) return
                readerController.cancelClose()
            }
            AtlasButton {
                id: tryAgain
                kind: "primary"
                text: I18n.t("unstored.tryAgain")
                onClicked: { for (const tab of unstoredDialog.tabs) if (tab) tab.retryStore() }
            }
            AtlasButton {
                text: I18n.t("unstored.close")
                onClicked: {
                    const ids = unstoredDialog.tabs.filter(tab => tab).map(tab => tab.sessionId)
                    unstoredDialog.answered = true
                    unstoredDialog.close()
                    for (const id of ids) readerController.letClose(id, true)
                }
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: unstoredDialog.close() }
        }
    }

    // ---- closing a book whose comments or bookmarks are not in its PDF yet
    Later {
        id: saveQuestionLater
        MessageWindow {
            id: saveQuestion
            property var tabs: []
            property bool answered: false
            readonly property var names: tabs.filter(tab => tab).map(tab => tab.sourcePath.split(/[\\/]/).pop())
            title: I18n.t("save.title")
            text: names.length === 1 ? I18n.t("close.saveOne", I18n.isolate(names[0]))
                : I18n.t("close.saveMany") + "\n" + names.slice(0, 6).map(name => I18n.isolate(name)).join("\n") + (names.length > 6 ? "\n…" : "")
            detail: I18n.t("close.kept")
            extra: AtlasCheckBox { id: closeNotAgain; Layout.fillWidth: true; text: I18n.t("question.notAgain") }
            onOpened: { answered = false; closeNotAgain.checked = false; saveFirst.forceActiveFocus(Qt.TabFocusReason) }
            onClosed: { tabs = []; if (!answered) readerController.cancelClose() }
            function finish(save) {
                const books = tabs.filter(tab => tab)
                const ids = books.map(tab => tab.sessionId)
                answered = true
                if (save && books.map(tab => tab.saveToClose()).indexOf(false) >= 0) readerController.cancelClose()
                if (closeNotAgain.checked) preferences.askBeforeClose = false
                close()
                if (!save) for (const id of ids) readerController.letClose(id, true)
            }
            AtlasButton { id: saveFirst; kind: "primary"; text: I18n.t("save.action"); onClicked: saveQuestion.finish(true) }
            AtlasButton { text: I18n.t("close.dontSave"); onClicked: saveQuestion.finish(false) }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: saveQuestion.close() }
        }
    }

    function askRevert(tab) { revertQuestionLater.get().tab = tab; revertQuestionLater.get().open() }
    Later {
        id: revertQuestionLater
        MessageWindow {
            id: revertQuestion
            property var tab: null
            warning: true
            title: I18n.t("save.revertTitle")
            text: I18n.t("save.revertQuestion")
            detail: I18n.t("save.revertDetail")
            onOpened: revertCancel.forceActiveFocus(Qt.TabFocusReason)
            onClosed: tab = null
            AtlasButton {
                text: I18n.t("save.revert")
                onClicked: { const book = revertQuestion.tab; revertQuestion.close(); if (book) book.revert() }
            }
            AtlasButton { id: revertCancel; kind: "primary"; text: I18n.t("prefs.cancel"); onClicked: revertQuestion.close() }
        }
    }

    Later {
        id: closeAllQuestionLater
        MessageWindow {
            id: closeAllQuestion
            property bool leaving: false
            property int tabs: 0
            title: I18n.t(leaving ? "app.name" : "tab.closeAll")
            text: I18n.t("closeAll.question", tabs)
            extra: AtlasCheckBox { id: closeAllNotAgain; Layout.fillWidth: true; text: I18n.t("question.notAgain") }
            onOpened: { closeAllNotAgain.checked = false; closeAllYes.forceActiveFocus(Qt.TabFocusReason) }
            AtlasButton {
                id: closeAllYes
                kind: "primary"
                text: I18n.t("tab.closeAll")
                onClicked: {
                    if (closeAllNotAgain.checked) preferences.askBeforeCloseAll = false
                    closeAllQuestion.close()
                    dialogs.closeAllAgreed(closeAllQuestion.leaving)
                }
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: closeAllQuestion.close() }
        }
    }

    Notices { id: notices }
}
