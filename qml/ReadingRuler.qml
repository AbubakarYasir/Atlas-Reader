import QtQuick

// A clear strip about three lines high that follows the pointer up and down the page.
// What is above and below is shaded, so the eye keeps its line. Without a mouse the strip
// stays where it is and the page moves through it.
Item {
    id: ruler

    required property Item view // the page: its `zoom` gives the height of the strip
    property real middle: height * 0.4
    readonly property real half: Math.max(24, 24 * view.zoom)
    readonly property real stripTop: Math.max(0, Math.min(height - 2 * half, middle - half))

    HoverHandler {
        parent: ruler.view
        enabled: ruler.visible
        onPointChanged: if (hovered) ruler.middle = point.position.y
    }
    Rectangle { width: parent.width; height: ruler.stripTop; color: Theme.readingShade }
    Rectangle { y: ruler.stripTop + 2 * ruler.half; width: parent.width; height: Math.max(0, parent.height - y); color: Theme.readingShade }
}
