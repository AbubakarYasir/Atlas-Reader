import QtQuick
import QtQuick.Effects

// The paper of a tip or a help card, the same as a menu's.
Item {
    RectangularShadow {
        anchors.fill: surface
        visible: !Theme.highContrast
        radius: surface.radius
        offset.y: 2
        blur: 8
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.4 : 0.16)
    }
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: Theme.radiusControl
        color: Theme.raised
        border.width: 1
        border.color: Theme.menuLine
    }
}
