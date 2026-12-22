import QtQuick
import QtQuick.Effects

// The paper of everything that floats: menus, tips, help cards, dialogs over the page.
Item {
    id: paper
    property int radius: Theme.radiusControl
    property color color: Theme.raised
    property color edge: Theme.menuLine
    // A dialog stands higher than a menu.
    readonly property bool high: radius > Theme.radiusControl

    RectangularShadow {
        anchors.fill: surface
        visible: !Theme.highContrast
        radius: surface.radius
        offset.y: paper.high ? 6 : 2
        blur: paper.high ? 20 : 8
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.4 : 0.16)
    }
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: paper.radius
        color: paper.color
        border.width: 1
        border.color: paper.edge
    }
}
