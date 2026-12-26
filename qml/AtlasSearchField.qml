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
    property var earlier: []      // earlier searches, offered by the arrow at the magnifier or the Down key
    signal cleared()
    signal earlierChosen()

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

    Keys.onDownPressed: (event) => {
        event.accepted = earlier.length > 0
        if (event.accepted) earlierMenu.popup(control, 0, control.height)
    }

    AbstractButton {
        id: earlierButton
        x: I18n.rtl ? control.width - width - 3 : 3
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        height: 22
        enabled: control.earlier.length > 0
        focusPolicy: Qt.NoFocus // the Down key opens it from the field
        hoverEnabled: enabled
        Accessible.ignored: !enabled
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: I18n.t("find.earlier")
        ToolTip.visible: hovered && !earlierMenu.visible
        ToolTip.delay: Theme.tipDelay
        ToolTip.text: I18n.t("find.earlier")
        onClicked: earlierMenu.popup(control, 0, control.height)
        background: Rectangle {
            radius: Theme.radiusSmall
            color: earlierButton.pressed || earlierMenu.visible ? Theme.pressed : earlierButton.hovered ? Theme.hover : "transparent"
        }
        contentItem: Item {
            IconImage {
                anchors.centerIn: parent
                source: Theme.icon("search")
                sourceSize.width: 14
                sourceSize.height: 14
                color: Theme.muted
            }
        }
        AtlasMenu {
            id: earlierMenu
            Repeater {
                model: control.earlier
                delegate: AtlasMenuItem {
                    required property string modelData
                    text: modelData
                    onTriggered: { control.text = modelData; control.forceActiveFocus(); control.earlierChosen() }
                }
            }
        }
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
