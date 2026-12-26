import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// The messages at the bottom of the window. A confirmation goes by itself; what is still
// going on (`busyText`) stays until it is over. A problem stays until it is closed, and
// the next one waits behind it, so none is lost to a "Text copied".
Item {
    id: notices
    anchors.fill: parent
    property string busyText: ""
    property string passing: ""
    property var problems: []
    readonly property bool problemShown: problems.length > 0
    readonly property Item closeButton: problemBar.closeButton // F6 comes here
    readonly property Item actionButton: toast.actionButton    // and here
    property string offered: ""   // the words of a button in the passing message
    property var offer: null      // and what it does

    function say(text, button, action) {
        offered = button || ""
        offer = action || null
        passing = text
        timer.restart()
        toast.announce(text, false)
    }
    function report(text) {
        if (problems.indexOf(text) < 0) problems = problems.concat([text])
        problemBar.announce(text, true)
    }
    function takeBack(text) { if (passing === text) passing = "" } // it is not so any more
    function closeProblem() { problems = problems.slice(1) }
    // It was put right, so nobody has to close it.
    function solved(text) { problems = problems.filter(p => p !== text) }
    onBusyTextChanged: if (busyText.length > 0) toast.announce(busyText, false)

    // Long enough to read: about fifteen letters a second.
    Timer {
        id: timer
        interval: notices.offer ? 12000 : Math.max(2500, 1000 + notices.passing.length * 65)
        // Not from under the hand of somebody about to press its button.
        onTriggered: if (toast.actionButton.hovered || toast.actionButton.activeFocus) restart(); else notices.passing = ""
    }

    component Notice: Popup {
        id: notice
        property string text: ""
        property bool problem: false
        property alias closeButton: closer
        property alias actionButton: actor
        // From the label: Accessible is not available on a Popup.
        function announce(words, urgent) { label.Accessible.announce(words, urgent ? Accessible.Assertive : Accessible.Polite) }
        x: Math.round((notices.width - width) / 2)
        width: Math.min(implicitWidth, 520, notices.width - Theme.xxl * 2)
        visible: text.length > 0
        padding: Theme.md
        closePolicy: Popup.NoAutoClose
        background: Rectangle { color: Theme.inkStrong; radius: Theme.radiusControl }
        contentItem: RowLayout {
            spacing: Theme.sm
            IconImage {
                Layout.alignment: Qt.AlignTop
                visible: notice.problem
                source: Theme.icon("warning")
                sourceSize.width: 18
                sourceSize.height: 18
                color: Theme.raised
            }
            Label {
                id: label
                Layout.fillWidth: true
                text: notice.text
                color: Theme.raised
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignLeft
            }
            AbstractButton {
                id: actor
                visible: !notice.problem && notices.offer !== null && notices.passing.length > 0
                text: notices.offered
                padding: Theme.xs
                hoverEnabled: true
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: text
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: { const run = notices.offer; notices.passing = ""; run() }
                contentItem: Label {
                    text: actor.text
                    color: Theme.raised
                    font.weight: Font.DemiBold
                    font.underline: actor.hovered
                }
                background: Rectangle {
                    color: actor.down ? Qt.alpha(Theme.raised, 0.3) : actor.hovered ? Qt.alpha(Theme.raised, 0.2) : "transparent"
                    radius: Theme.radiusSmall
                    border.width: actor.visualFocus ? 2 : 0
                    border.color: Theme.raised
                }
            }
            AtlasIconButton {
                id: closer
                Layout.alignment: Qt.AlignTop
                visible: notice.problem
                implicitWidth: Theme.touch ? 40 : 24
                implicitHeight: Theme.touch ? 40 : 24
                iconSize: 14
                cornerRadius: Theme.radiusSmall
                iconName: "dismiss"
                iconColor: Theme.raised
                hoverColor: Qt.alpha(Theme.raised, 0.2)
                text: I18n.t("action.close")
                onClicked: notices.closeProblem()
            }
        }
    }
    Notice {
        id: problemBar
        objectName: "problemBar"
        problem: true
        text: notices.problems.length > 0 ? notices.problems[0] : ""
        y: notices.height - height - 56
    }
    Notice {
        id: toast
        objectName: "toast"
        text: notices.passing || notices.busyText
        y: (problemBar.visible ? problemBar.y - Theme.sm : notices.height - 56) - height
    }
}
