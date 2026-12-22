import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// "120%" in one field with a list, as in Foxit: type a zoom and press Enter, or choose one.
// A number beyond the limits becomes the limit.
Rectangle {
    id: box
    required property var view
    property bool listOpen: false
    signal listRequested()
    signal done()
    readonly property string shown: Math.round(view.zoom * 100) + "%"

    implicitWidth: field.width + arrow.width + 2
    radius: Theme.radiusSmall
    color: Theme.raised
    border.width: field.activeFocus ? Theme.fieldFocusLine : 1
    border.color: field.activeFocus ? Theme.focusRing : Theme.controlBorder
    TextInput {
        id: field
        activeFocusOnTab: true
        width: 46
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        horizontalAlignment: Text.AlignHCenter
        color: Theme.ink
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.pixelSize: Theme.fontCaption
        maximumLength: 9
        clip: true
        selectByMouse: true
        Accessible.role: Accessible.EditableText
        Accessible.name: I18n.t("zoom.percent", Math.round(box.view.zoom * 100))
        Accessible.description: "Ctrl+M"
        Binding on text {
            when: !field.activeFocus
            restoreMode: Binding.RestoreNone // the number stays, chosen, when typing begins
            value: box.shown
        }
        onAccepted: {
            const typed = I18n.number(text.replace(/[%\u066A\s]/g, ""))
            if (!(typed > 0)) { text = box.shown; selectAll(); return }
            box.view.zoom = typed / 100
            box.view.forceActiveFocus()
        }
        onActiveFocusChanged: if (activeFocus) selectAll(); else box.done()
        Keys.onEscapePressed: box.view.forceActiveFocus()
        Keys.onPressed: event => {
            const alt = (event.modifiers & Qt.AltModifier) !== 0
            if (event.key === Qt.Key_Down && alt) box.listRequested()
            else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                box.view.zoomStep(event.key === Qt.Key_Up ? 1 : -1)
                text = box.shown
                selectAll()
            } else return
            event.accepted = true
        }
    }
    AbstractButton {
        id: arrow
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 1 }
        width: Theme.touch ? 28 : 16
        hoverEnabled: true
        focusPolicy: Qt.NoFocus // Alt+Down in the field opens the list
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: I18n.t("zoom.level")
        onClicked: box.listRequested()
        background: Rectangle {
            radius: Theme.radiusSmall
            color: arrow.down || box.listOpen ? Theme.pressed : arrow.hovered ? Theme.hover : "transparent"
        }
        contentItem: IconImage {
            source: Theme.icon("chevron_down")
            sourceSize.width: 10
            sourceSize.height: 10
            fillMode: Image.Pad
            color: Theme.ink
        }
    }
}
