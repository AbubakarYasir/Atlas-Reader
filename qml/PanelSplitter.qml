import QtQuick

// The edge of a side panel: drag it, or use the arrow keys, to make the panel wider or
// narrower. A double click hides the panel (Foxit).
Rectangle {
    id: edge

    property bool trailing: false // the panel stands after the edge, not before it
    property int panelWidth: 240
    signal moved(int width)
    signal hideRequested()

    readonly property int outward: LayoutMirroring.enabled === trailing ? 1 : -1 // the side to which the panel grows
    implicitWidth: Theme.splitter
    color: hover.hovered || drag.active ? Theme.hover : Theme.pressed
    border.width: Theme.markWidth(activeFocus && atlasAccessibility.keyboardInUse, false, hover.hovered)
    border.color: Theme.markColor(activeFocus)
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: I18n.t("panel.resize")
    Accessible.focusable: true
    Keys.onLeftPressed: moved(panelWidth - 16 * outward)
    Keys.onRightPressed: moved(panelWidth + 16 * outward)

    HoverHandler { id: hover; cursorShape: Qt.SizeHorCursor }
    DragHandler {
        id: drag
        target: null
        yAxis.enabled: false
        property int startWidth: 0
        onActiveChanged: if (active) startWidth = edge.panelWidth
        onTranslationChanged: if (active) edge.moved(startWidth + translation.x * edge.outward)
    }
    TapHandler { onDoubleTapped: edge.hideRequested() }
}
