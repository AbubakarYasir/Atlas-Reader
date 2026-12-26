import QtQuick
import QtQuick.Controls.Basic

// The scroll bar of every list and of the page. It shows whenever there is more to see,
// so the reader always knows where in the book or the list they are.
ScrollBar {
    id: bar
    readonly property real length: orientation === Qt.Vertical ? height : width

    visible: policy !== ScrollBar.AlwaysOff && length * (1 - size) >= 1 // not for part of a pixel
    minimumSize: length > 0 ? Math.min(1, Theme.scrollThumbMinimum / length) : 0
    padding: 2
    // A press beside the thumb goes one screen towards it, again and again while it is held,
    // as in Windows; with Shift it goes straight there.
    property var turn: (screens) => { position = Math.max(0, Math.min(1 - size, position + screens * size)) }
    MouseArea {
        id: track
        property real at: 0
        readonly property int towards: at < bar.visualPosition ? -1 : at > bar.visualPosition + bar.visualSize ? 1 : 0
        property int began: 0
        function placeOf(mouse) { return Math.max(0, Math.min(1, (bar.orientation === Qt.Vertical ? mouse.y : mouse.x) / Math.max(1, bar.length))) }
        anchors.fill: parent
        z: 1
        onPressed: (mouse) => {
            at = placeOf(mouse)
            began = towards
            mouse.accepted = began !== 0 && !(mouse.modifiers & Qt.ShiftModifier)
            if (mouse.accepted) { bar.turn(began); again.interval = 400; again.start() }
        }
        onPositionChanged: (mouse) => at = placeOf(mouse)
        onReleased: again.stop()
        onCanceled: again.stop()
        Timer {
            id: again
            repeat: true
            onTriggered: { interval = 60; if (track.towards === track.began) bar.turn(track.began) }
        }
    }
    implicitWidth: orientation === Qt.Vertical ? Theme.scrollBar : 0
    implicitHeight: orientation === Qt.Vertical ? 0 : Theme.scrollBar
    background: null // Qt's own is a solid bar in Windows high contrast
    contentItem: Item {
        implicitWidth: Theme.scrollBar - 4
        implicitHeight: Theme.scrollBar - 4
        Rectangle {
            readonly property int thickness: bar.hovered || bar.pressed || Theme.touch ? Theme.scrollBar - 4 : Theme.scrollBar - 7
            anchors.centerIn: parent
            width: bar.orientation === Qt.Vertical ? thickness : parent.width
            height: bar.orientation === Qt.Vertical ? parent.height : thickness
            radius: thickness / 2
            color: bar.pressed ? Theme.ink : bar.hovered ? Theme.muted : Theme.controlBorder
        }
    }
}
