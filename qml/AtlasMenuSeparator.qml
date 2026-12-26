import QtQuick
import QtQuick.Controls.Basic

// The line between two groups of a menu. The menu decides whether it is needed.
MenuSeparator {
    id: line
    property var separatorOf: null
    readonly property bool needed: separatorOf !== null && separatorOf.separates(line)
    visible: needed
    height: needed ? implicitHeight : 0
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    leftPadding: mirrored ? 0 : inset
    rightPadding: mirrored ? inset : 0
    readonly property int inset: separatorOf !== null && separatorOf.hasGutter ? Theme.sm + Theme.menuGutter : Theme.sm
    contentItem: Rectangle {
        implicitHeight: 1
        color: Theme.menuLine
    }
}
