import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Search box (Windows instant search): a magnifier at the start, the prompt as
// placeholder, and a clear button at the end once something is typed. Esc
// clears the text first; with nothing typed it is left to the owner (close a
// bar, give focus back). One look for every search in Atlas.
AtlasTextField {
    id: control

    readonly property int iconBox: 28
    property bool escClears: true // a bar that closes on Esc at once says no
    signal cleared()

    // Placed explicitly by the interface direction, so the magnifier always
    // sits at the start and the clear button at the end in every language.
    LayoutMirroring.enabled: false
    leftPadding: I18n.rtl ? (text.length > 0 ? iconBox : Theme.sm) : iconBox
    rightPadding: I18n.rtl ? iconBox : (text.length > 0 ? iconBox : Theme.sm)
    // The prompt follows the interface; typed text follows its own script.
    horizontalAlignment: text.length === 0 ? (I18n.rtl ? TextInput.AlignRight : TextInput.AlignLeft)
                       : (/[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFF]/.test(text) ? TextInput.AlignRight : TextInput.AlignLeft)
    Accessible.role: Accessible.EditableText

    function clear() {
        text = ""
        cleared()
    }

    Keys.onEscapePressed: (event) => {
        if (escClears && text.length > 0) { clear(); event.accepted = true }
        else event.accepted = false
    }

    IconImage {
        x: I18n.rtl ? control.width - width - 8 : 8
        anchors.verticalCenter: parent.verticalCenter
        source: Theme.icon("search")
        sourceSize.width: 14
        sourceSize.height: 14
        color: Theme.muted
        Accessible.ignored: true
    }

    AbstractButton {
        id: clearButton
        visible: control.text.length > 0
        width: 22
        height: 22
        x: I18n.rtl ? 4 : control.width - width - 4
        anchors.verticalCenter: parent.verticalCenter
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        Accessible.role: Accessible.Button
        Accessible.name: I18n.t("search.clear")
        ToolTip.visible: hovered
        ToolTip.delay: Theme.tipDelay
        ToolTip.text: I18n.t("search.clear")
        onClicked: { control.clear(); control.forceActiveFocus() }
        background: Rectangle {
            radius: Theme.radiusSmall
            color: clearButton.pressed ? Theme.pressed : clearButton.hovered ? Theme.hover : "transparent"
        }
        contentItem: IconImage {
            source: Theme.icon("dismiss")
            sourceSize.width: 12
            sourceSize.height: 12
            color: Theme.ink
        }
    }
}
