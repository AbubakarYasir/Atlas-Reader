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
    implicitWidth: orientation === Qt.Vertical ? Theme.scrollBar : 0
    implicitHeight: orientation === Qt.Vertical ? 0 : Theme.scrollBar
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
