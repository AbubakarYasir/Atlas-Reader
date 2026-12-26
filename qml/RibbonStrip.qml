import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// The rows of ribbon commands, one for each tab. When the window is too narrow for a
// row, an arrow at the edge brings the rest into view, as in Office; so do the wheel,
// a finger, and the keyboard going to a button that is out of sight.
Item {
    id: strip
    default property alias rows: slide.flickableData
    property int current: 0
    property bool rtl: false
    readonly property Item row: slide.contentItem.children[current] || null
    readonly property bool overflows: slide.contentWidth > slide.width + 1
    readonly property real most: slide.contentWidth - slide.width
    readonly property alias contentX: slide.contentX

    function toStart() {
        glide.stop()
        slide.contentX = rtl ? Math.max(0, most) : 0
    }
    function goTo(x, smoothly) {
        glide.stop()
        const to = Math.min(Math.max(0, most), Math.max(0, x))
        if (!smoothly || Theme.fast === 0) { slide.contentX = to; return }
        glide.to = to
        glide.start()
    }
    function reveal(item) {
        for (let up = item; up; up = up.parent) {
            if (up !== slide.contentItem) continue
            const x = item.mapToItem(slide.contentItem, 0, 0).x
            if (x < slide.contentX + edge) goTo(x - edge, false)
            else if (x + item.width > slide.contentX + slide.width - edge) goTo(x + item.width + edge - slide.width, false)
            return
        }
    }
    readonly property int edge: Theme.touch ? 32 : 24

    onRowChanged: toStart()
    onRtlChanged: toStart()
    readonly property Item keyboardAt: Window.activeFocusItem
    onKeyboardAtChanged: if (overflows) reveal(keyboardAt)

    Flickable {
        id: slide
        anchors.fill: parent
        contentWidth: Math.max(width, strip.row ? strip.row.implicitWidth + 2 * strip.row.anchors.leftMargin : 0)
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: strip.overflows
        clip: strip.overflows
        onWidthChanged: strip.toStart()
        onContentWidthChanged: strip.toStart()
        NumberAnimation { id: glide; target: slide; property: "contentX"; duration: Theme.fast; easing.type: Easing.OutCubic }
    }
    WheelHandler {
        enabled: strip.overflows
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        orientation: Qt.Vertical
        onWheel: event => strip.goTo(slide.contentX - event.angleDelta.y * (strip.rtl ? -1 : 1), false)
    }

    component EdgeArrow: AbstractButton {
        property bool toLeft
        x: toLeft ? 0 : strip.width - width
        width: strip.edge
        height: strip.height
        visible: strip.overflows && (toLeft ? slide.contentX > 1 : slide.contentX < strip.most - 1)
        hoverEnabled: true
        autoRepeat: true
        focusPolicy: Qt.NoFocus
        Accessible.ignored: true // the keyboard and a screen reader reach every button without it
        onClicked: strip.goTo(slide.contentX + (toLeft ? -1 : 1) * slide.width * 0.6, true)
        background: Rectangle {
            color: parent.down ? Theme.pressed : parent.hovered ? Theme.hover : Theme.chrome
            Rectangle { x: parent.parent.toLeft ? parent.width - 1 : 0; width: 1; height: parent.height; color: Theme.chromeLine }
        }
        contentItem: Item {
            IconImage {
                anchors.centerIn: parent
                source: Theme.icon(parent.parent.toLeft ? "chevron_left" : "chevron_right")
                sourceSize: Qt.size(16, 16)
                color: Theme.ink
            }
        }
    }
    EdgeArrow { objectName: "ribbonLeft"; toLeft: true }
    EdgeArrow { objectName: "ribbonRight"; toLeft: false }
}
