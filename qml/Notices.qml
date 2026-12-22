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

    function say(text) {
        passing = text
        timer.restart()
        toast.announce(text, false)
    }
    function report(text) {
        if (problems.indexOf(text) < 0) problems = problems.concat([text])
        problemBar.announce(text, true)
    }
    function closeProblem() { problems = problems.slice(1) }
    // It was put right, so nobody has to close it.
    function solved(text) { problems = problems.filter(p => p !== text) }
    onBusyTextChanged: if (busyText.length > 0) toast.announce(busyText, false)

    // Long enough to read: about fifteen letters a second.
    Timer { id: timer; interval: Math.max(2500, 1000 + notices.passing.length * 65); onTriggered: notices.passing = "" }

    component Notice: Popup {
        id: notice
        property string text: ""
        property bool problem: false
        property alias closeButton: closer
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
