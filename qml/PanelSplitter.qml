import QtQuick

// The edge of a side panel, as in Foxit: drag it, or use the arrow keys, to make the panel
// wider or narrower. The small arrow in its middle, Enter or a double click hides the panel
// and brings it back.
Rectangle {
    id: edge

    property bool trailing: false // the panel stands after the edge, not before it
    property bool open: true
    property string name: ""      // of the panel, for the tip and for screen readers
    property int panelWidth: 240
    property int narrowest: 160
    property int widest: 480
    signal moved(int width)
    signal toggled()

    readonly property int outward: LayoutMirroring.enabled === trailing ? 1 : -1 // the side to which the panel grows
    readonly property bool atArrow: hover.hovered && Math.abs(hover.point.position.y - height / 2) <= arrow.height / 2
    // What a screen reader says of a slider.
    readonly property int value: open ? panelWidth : 0
    readonly property int minimumValue: narrowest
    readonly property int maximumValue: widest
    readonly property int stepSize: 16

    implicitWidth: Theme.splitter
    color: drag.active || hover.hovered && open ? Theme.hover : Theme.pressed
    border.width: Theme.markWidth(activeFocus && atlasAccessibility.keyboardInUse, false, hover.hovered)
    border.color: Theme.markColor(activeFocus)
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: I18n.t("panel.resize") + ", " + name
    Accessible.description: I18n.t(open ? "panel.hideThis" : "panel.showThis")
    Accessible.focusable: true
    function resize(width) { if (open) moved(Math.max(narrowest, Math.min(widest, width))) }
    Keys.onLeftPressed: resize(panelWidth - stepSize * outward)
    Keys.onRightPressed: resize(panelWidth + stepSize * outward)
    Keys.onReturnPressed: toggled()
    Keys.onEnterPressed: toggled()
    Keys.onSpacePressed: toggled()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) resize(narrowest)
        else if (event.key === Qt.Key_End) resize(widest)
        else return
        event.accepted = true
    }

    // The side of the panel. In the contrast themes nothing else parts it from the page.
    Rectangle {
        visible: edge.open
        anchors.left: edge.trailing ? undefined : parent.left
        anchors.right: edge.trailing ? parent.right : undefined
        width: 1; height: parent.height
        color: Theme.chromeLine
    }
    Rectangle {
        id: arrow
        anchors.centerIn: parent
        width: parent.width
        height: 48
        color: edge.atArrow ? Theme.selectedRow : "transparent"
        MenuCaret {
            anchors.centerIn: parent
            rotation: edge.outward > 0 === edge.open ? 90 : -90
            color: Theme.ink
        }
    }
    AtlasToolTip {
        visible: edge.atArrow && !drag.active
        text: I18n.t(edge.open ? "panel.hideThis" : "panel.showThis")
    }

    HoverHandler { id: hover; cursorShape: edge.atArrow || !edge.open ? Qt.PointingHandCursor : Qt.SizeHorCursor }
    DragHandler {
        id: drag
        target: null
        enabled: edge.open
        yAxis.enabled: false
        property int startWidth: 0
        onActiveChanged: if (active) startWidth = edge.panelWidth
        onTranslationChanged: if (active) edge.moved(startWidth + translation.x * edge.outward)
    }
    TapHandler {
        onTapped: (point) => { if (!edge.open || Math.abs(point.position.y - edge.height / 2) <= arrow.height / 2) edge.toggled() }
        onDoubleTapped: (point) => { if (edge.open && Math.abs(point.position.y - edge.height / 2) > arrow.height / 2) edge.toggled() }
    }
}
