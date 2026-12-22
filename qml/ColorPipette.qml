import QtQuick
import QtQuick.Controls.Basic
import Atlas.Reader

// Takes a colour from what the window shows: a click, or the arrow keys and Enter. Esc leaves.
Popup {
    id: pipette
    signal picked(color value)

    property point at: Qt.point(0, 0)
    property bool byKey: false
    property Item from: null            // what had the keyboard
    readonly property color found: opened ? colors.at(at.x, at.y) : "transparent"

    function start(window) {
        if (!colors.take(window)) return
        from = window.activeFocusItem
        byKey = false
        at = Qt.point(window.width / 2, window.height / 2)
        open()
        field.forceActiveFocus()
    }
    function take() { const value = found; close(); if (value.a > 0) picked(value) }
    function move(across, down) {
        byKey = true
        at = Qt.point(Math.max(0, Math.min(width - 1, at.x + across)), Math.max(0, Math.min(height - 1, at.y + down)))
    }

    parent: Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    padding: 0
    focus: true
    closePolicy: Popup.CloseOnEscape
    background: null
    onClosed: if (from) from.forceActiveFocus(Qt.PopupFocusReason)

    WindowColors { id: colors }
    contentItem: Item {
        id: field
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        focus: true
        Accessible.role: Accessible.Pane
        Accessible.name: I18n.t("comment.pickColor")
        Accessible.description: CommentTools.usualColorName(pipette.found)
        Keys.onPressed: (event) => {
            const step = event.modifiers & Qt.ShiftModifier ? 10 : 1
            event.accepted = true
            if (event.key === Qt.Key_Left) pipette.move(-step, 0)
            else if (event.key === Qt.Key_Right) pipette.move(step, 0)
            else if (event.key === Qt.Key_Up) pipette.move(0, -step)
            else if (event.key === Qt.Key_Down) pipette.move(0, step)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) pipette.take()
            else event.accepted = false
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.CrossCursor
            onPositionChanged: (mouse) => { pipette.byKey = false; pipette.at = Qt.point(mouse.x, mouse.y) }
            onClicked: (mouse) => {
                pipette.at = Qt.point(mouse.x, mouse.y)
                if (mouse.button === Qt.LeftButton) pipette.take(); else pipette.close()
            }
        }
        Rectangle {   // the spot, when there is no pointer on it
            visible: pipette.byKey
            x: pipette.at.x - width / 2
            y: pipette.at.y - height / 2
            width: 13; height: 13
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.focusRing
        }
        Rectangle {
            readonly property bool leftward: pipette.at.x + width + Theme.xl > pipette.width
            readonly property bool upward: pipette.at.y + height + Theme.xl > pipette.height
            x: pipette.at.x + (leftward ? -width - Theme.md : Theme.md)
            y: pipette.at.y + (upward ? -height - Theme.md : Theme.md)
            width: sample.width + code.implicitWidth + Theme.sm * 3
            height: 32
            color: Theme.raised
            border.width: 1
            border.color: Theme.controlBorder
            radius: Theme.radiusSmall
            Rectangle {
                id: sample
                x: Theme.sm
                anchors.verticalCenter: parent.verticalCenter
                width: 20; height: 20
                color: pipette.found
                border.width: 1
                border.color: Theme.controlBorder
            }
            Label {
                id: code
                anchors { left: sample.right; leftMargin: Theme.sm; verticalCenter: parent.verticalCenter }
                text: CommentTools.usualColorName(pipette.found)
                color: Theme.ink
                font.pixelSize: Theme.fontCaption
            }
        }
    }
}
