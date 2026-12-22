import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Reader dialogs (N4.5): Zoom To (Ctrl+M), Word Count and the confirmation
// shown before a document link opens a web page. Shared by every tab.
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
        linkDialog.url = url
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

    component DialogFrame: Popup {
        modal: true
        focus: true
        x: Math.round((dialogs.width - width) / 2)
        y: Math.round((dialogs.height - height) / 3)
        width: Math.min(420, dialogs.width - 40)
        padding: Theme.xl
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: TipSurface { radius: Theme.radiusSurface }
    }
    component Title: Label {
        Layout.fillWidth: true
        font.family: I18n.uiFamily
        horizontalAlignment: Text.AlignLeft
        color: Theme.ink
        font.pixelSize: Theme.fontHeading
        font.weight: Font.DemiBold
    }

    // ---- Zoom To (Foxit: View → Zoom → Zoom To…)
    DialogFrame {
        id: zoomDialog
        width: Math.min(340, dialogs.width - 40)
        function apply() {
            const value = parseFloat(zoomField.text)
            if (!(value > 0)) { zoomField.wrong = true; zoomField.forceActiveFocus(); return }
            if (dialogs.view) dialogs.view.zoom = Math.max(0.05, Math.min(64, value / 100))
            close()
            if (dialogs.view) dialogs.view.forceActiveFocus()
        }
        contentItem: ColumnLayout {
            Accessible.role: Accessible.Dialog
            Accessible.name: I18n.t("zoom.zoomTo")
            spacing: Theme.md
            Title { text: I18n.t("zoom.zoomTo") }
            RowLayout {
                Label { text: I18n.t("zoom.magnification"); color: Theme.ink }
                AtlasTextField {
                    id: zoomField
                    Layout.preferredWidth: 90
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    validator: DoubleValidator { bottom: 0; decimals: 1 } // past 5 to 6400 the nearest is taken
                    onTextEdited: wrong = false
                    horizontalAlignment: Text.AlignRight
                    Accessible.name: I18n.t("zoom.magnification")
                    onAccepted: zoomDialog.apply()
                }
                Label { text: "%"; color: Theme.muted }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                AtlasButton { kind: "primary"; Layout.minimumWidth: 88; text: I18n.t("prefs.ok"); onClicked: zoomDialog.apply() }
                AtlasButton { Layout.minimumWidth: 88; text: I18n.t("prefs.cancel"); onClicked: zoomDialog.close() }
            }
        }
    }

    // ---- Word Count (Foxit: View → Word Count)
    DialogFrame {
        id: wordDialog
        property int words: -1
        property int characters: 0
        property int pages: 0
        property var parts: ({})
        readonly property bool some: parts.selectionWords !== undefined
        component Count: Label {
            property int number
            text: I18n.isolate(number.toLocaleString(Qt.locale(I18n.language), "f", 0))
            color: Theme.ink
        }
        component Heading: Label { color: Theme.muted }
        contentItem: ColumnLayout {
            Accessible.role: Accessible.Dialog
            Accessible.name: I18n.t("wordCount.title")
            spacing: Theme.md
            Title { text: I18n.t("wordCount.title") }
            AtlasSpinner {
                Layout.alignment: Qt.AlignHCenter
                busy: wordDialog.words < 0
            }
            Label {
                visible: wordDialog.words < 0
                text: I18n.t("wordCount.counting")
                color: Theme.muted
            }
            GridLayout {
                visible: wordDialog.words >= 0
                columns: wordDialog.some ? 4 : 3
                columnSpacing: Theme.xl
                rowSpacing: Theme.sm
                Item { implicitWidth: 1; implicitHeight: 1 }
                Heading { text: I18n.t("wordCount.selection"); visible: wordDialog.some }
                Heading { text: I18n.t("wordCount.page") }
                Heading { text: I18n.t("wordCount.book") }
                Heading { text: I18n.t("wordCount.words") }
                Count { number: wordDialog.parts.selectionWords || 0; visible: wordDialog.some }
                Count { number: wordDialog.parts.pageWords || 0 }
                Count { number: wordDialog.words }
                Heading { text: I18n.t("wordCount.characters") }
                Count { number: wordDialog.parts.selectionCharacters || 0; visible: wordDialog.some }
                Count { number: wordDialog.parts.pageCharacters || 0 }
                Count { number: wordDialog.characters }
                Heading { text: I18n.t("wordCount.pages") }
                Item { implicitWidth: 1; implicitHeight: 1; visible: wordDialog.some }
                Item { implicitWidth: 1; implicitHeight: 1 }
                Count { number: wordDialog.pages }
            }
            Label {
                Layout.fillWidth: true
                visible: wordDialog.words === 0
                text: I18n.t("find.noText")
                color: Theme.warning
                wrapMode: Text.WordWrap
            }
            AtlasButton {
                Layout.alignment: Qt.AlignRight
                kind: "primary"
                text: I18n.t("action.close")
                onClicked: wordDialog.close()
            }
        }
    }

    // ---- external link confirmation (Foxit: Trust Manager asks before a web link opens)
    DialogFrame {
        id: linkDialog
        property string url: ""
        readonly property bool email: /^mailto:/i.test(url)
        width: Math.min(480, dialogs.width - 40)
        contentItem: ColumnLayout {
            Accessible.role: Accessible.Dialog
            Accessible.name: I18n.t(linkDialog.email ? "link.emailTitle" : "link.title")
            spacing: Theme.md
            Title { text: I18n.t(linkDialog.email ? "link.emailTitle" : "link.title") }
            Label {
                Layout.fillWidth: true
                text: I18n.t(linkDialog.email ? "link.emailBody" : "link.body")
                color: Theme.ink
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignLeft
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: urlText.implicitHeight + Theme.md
                color: Theme.sunken
                radius: Theme.radiusControl
                Text {
                    id: urlText
                    anchors.fill: parent
                    anchors.margins: Theme.sm
                    text: I18n.ltr(linkDialog.url.replace(/^mailto:/i, ""))
                    color: Theme.ink
                    font.pixelSize: Theme.fontCaption
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                    LayoutMirroring.enabled: false
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                AtlasButton {
                    kind: "primary"
                    iconName: "open"
                    text: I18n.t(linkDialog.email ? "link.emailOpen" : "link.open")
                    onClicked: {
                        if (!readerController.openExternalLink(linkDialog.url))
                            dialogs.showProblem(I18n.t("link.blocked"))
                        linkDialog.close()
                    }
                }
                AtlasButton {
                    iconName: "copy"
                    text: I18n.t("link.copy")
                    onClicked: { readerController.copyText(linkDialog.url); linkDialog.close() }
                }
                AtlasButton { text: I18n.t("prefs.cancel"); onClicked: linkDialog.close() }
            }
        }
    }

    // ---- changes that could not be stored (a full disk, a locked profile)
    DialogFrame {
        id: unstoredDialog
        property var tabs: []
        property bool answered: false
        // Stored after all: closing goes on by itself.
        readonly property bool settled: tabs.every(tab => !tab || !tab.heldOpen)
        onSettledChanged: if (settled && opened) { answered = true; close() }
        width: Math.min(480, dialogs.width - 40)
        closePolicy: Popup.CloseOnEscape
        onOpened: { answered = false; tryAgain.forceActiveFocus() }
        onClosed: {
            tabs = []
            if (answered) return
            readerController.cancelClose()
            dialogs.closeCancelled()
        }
        contentItem: ColumnLayout {
            Accessible.role: Accessible.AlertMessage
            Accessible.name: I18n.t("unstored.title")
            Accessible.description: I18n.t("unstored.body")
            spacing: Theme.md
            Title { text: I18n.t("unstored.title") }
            Label {
                Layout.fillWidth: true
                text: I18n.t("unstored.body")
                color: Theme.ink
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignLeft
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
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
