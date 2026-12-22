import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Reader dialogs (N4.5): Zoom To (Ctrl+M), Word Count, the confirmation shown before a
// document link opens a web page, and the short messages. Shared by every tab.
Item {
    id: dialogs
    anchors.fill: parent

    property var view: null

    function openZoomTo(v) {
        view = v
        zoomField.text = String(Math.round(v.zoom * 100))
        zoomDialog.open()
        zoomField.forceActiveFocus()
        zoomField.selectAll()
    }
    function openWordCount(v) {
        view = v
        wordDialog.words = -1
        wordDialog.open()
        v.requestWordCount()
    }
    function confirmLink(url) {
        if (preferences.trustsLink(url) && readerController.openExternalLink(url)) return
        linkDialog.url = url
        trustSite.checked = false
        linkDialog.open()
    }
    // Closing was asked for while changes could not be stored on this PC.
    signal closeCancelled()
    function askUnstored(tab) {
        if (unstoredDialog.tabs.indexOf(tab) < 0) unstoredDialog.tabs = unstoredDialog.tabs.concat([tab])
        unstoredDialog.open()
    }
    function showToast(text) { show(text, false) }
    // Why something did not happen, and what to do. It stays until it is closed.
    function showProblem(text) { show(text, true) }
    function show(text, problem) {
        toast.text = text
        toast.problem = problem
        toast.open()
        // Announced from the label: Accessible is not available on a Popup, so
        // screen readers never heard "Saved" or a save error.
        toastLabel.Accessible.announce(text, problem ? Accessible.Assertive : Accessible.Polite)
        if (problem) toastTimer.stop()
        else toastTimer.restart()
    }
    readonly property bool problemShown: toast.opened && toast.problem
    function closeProblem() { toast.close() }

    Connections {
        target: dialogs.view
        ignoreUnknownSignals: true
        function onWordCountReady(words, characters, pages, parts) {
            wordDialog.parts = parts
            wordDialog.words = words
            wordDialog.characters = characters
            wordDialog.pages = pages
        }
    }

    // ---- Zoom To (Foxit: View → Zoom → Zoom To…)
    DialogWindow {
        id: zoomDialog
        title: I18n.t("zoom.zoomTo")
        bodyWidth: 260
        onClosed: if (dialogs.view) dialogs.view.forceActiveFocus()
        function apply() {
            const value = I18n.number(zoomField.text)
            if (!(value > 0)) { zoomField.wrong = true; zoomField.forceActiveFocus(); return }
            if (dialogs.view) dialogs.view.zoom = Math.max(0.05, Math.min(64, value / 100))
            close()
        }
        body: ColumnLayout {
            Accessible.role: Accessible.Dialog
            Accessible.name: zoomDialog.title
            spacing: Theme.lg
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { Layout.fillWidth: true; horizontalAlignment: Text.AlignLeft; text: I18n.t("zoom.magnification"); color: Theme.ink }
                AtlasTextField {
                    id: zoomField
                    Layout.preferredWidth: 90
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    onTextEdited: wrong = false
                    horizontalAlignment: Text.AlignRight
                    Accessible.name: I18n.t("zoom.magnification")
                    onAccepted: zoomDialog.apply()
                }
                Label { text: "%"; color: Theme.ink }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: Theme.sm
                AtlasButton { kind: "primary"; text: I18n.t("prefs.ok"); onClicked: zoomDialog.apply() }
                AtlasButton { text: I18n.t("prefs.cancel"); onClicked: zoomDialog.close() }
            }
        }
    }

    // ---- Word Count (Foxit: View → Word Count)
    DialogWindow {
        id: wordDialog
        title: I18n.t("wordCount.title")
        property int words: -1
        property int characters: 0
        property int pages: 0
        property var parts: ({})
        readonly property bool some: parts.selectionWords !== undefined
        readonly property var facts: [
            { name: I18n.t("wordCount.pages"), selection: -1, page: -1, book: pages },
            { name: I18n.t("wordCount.words"), selection: parts.selectionWords || 0, page: parts.pageWords || 0, book: words },
            { name: I18n.t("wordCount.characters"), selection: parts.selectionCharacters || 0, page: parts.pageCharacters || 0, book: characters }
        ]
        bodyWidth: some ? 400 : 320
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
                    Fact { horizontalAlignment: Text.AlignLeft }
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
                        Fact { horizontalAlignment: Text.AlignLeft; text: factRow.modelData.name }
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

    // ---- external link confirmation (Foxit: Trust Manager asks before a web link opens)
    MessageWindow {
        id: linkDialog
        property string url: ""
        readonly property bool email: /^mailto:/i.test(url)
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
                horizontalAlignment: TextEdit.AlignLeft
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

    // ---- changes that could not be stored (a full disk, a locked profile)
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
            updates.stayOpen()
            dialogs.closeCancelled()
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

    // ---- one message at a time: a short confirmation, or a problem
    Popup {
        id: toast
        property string text: ""
        property bool problem: false
        x: Math.round((dialogs.width - width) / 2)
        y: dialogs.height - height - 56
        width: Math.min(implicitWidth, 520, dialogs.width - Theme.xxl * 2)
        padding: Theme.md
        closePolicy: Popup.NoAutoClose
        background: Rectangle { color: Theme.inkStrong; radius: Theme.radiusControl }
        contentItem: RowLayout {
            spacing: Theme.sm
            IconImage {
                Layout.alignment: Qt.AlignTop
                visible: toast.problem
                source: Theme.icon("warning")
                sourceSize.width: 18
                sourceSize.height: 18
                color: Theme.raised
            }
            Label {
                id: toastLabel
                Layout.fillWidth: true
                text: toast.text
                color: Theme.raised
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignLeft
            }
            AtlasIconButton {
                Layout.alignment: Qt.AlignTop
                visible: toast.problem
                implicitWidth: Theme.touch ? 40 : 24
                implicitHeight: Theme.touch ? 40 : 24
                iconSize: 14
                cornerRadius: Theme.radiusSmall
                iconName: "dismiss"
                iconColor: Theme.raised
                hoverColor: Qt.alpha(Theme.raised, 0.2)
                text: I18n.t("action.close")
                onClicked: toast.close()
            }
        }
        // Long enough to read: about fifteen letters a second.
        Timer { id: toastTimer; interval: Math.max(2500, 1000 + toast.text.length * 65); onTriggered: toast.close() }
    }
}
