import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects

// The card under a ribbon or title bar button after a short wait: its name and
// shortcut, then what it does. One card serves the whole bar, because a button that
// is switched off gets no mouse events of its own and still has to explain itself.
// A button takes part by having `helpText`, and may have `helpTitle` and `helpKeys`.
Item {
    id: help

    required property Item bar
    readonly property bool shown: card.visible
    function dismiss() { dismissed = true }
    property Item target: null
    property bool dismissed: false // pressed: no card until the mouse goes elsewhere

    function buttonAt(x, y) {
        let item = bar
        let at = Qt.point(x, y)
        while (item) {
            const child = item.childAt(at.x, at.y)
            if (!child) return null
            if (child.helpText !== undefined) return child
            at = item.mapToItem(child, at.x, at.y)
            item = child
        }
        return null
    }
    function focused() {
        const item = bar.Window.activeFocusItem
        if (!item || item.helpText === undefined || !item.visualFocus) return null
        for (let up = item.parent; up; up = up.parent) if (up === bar) return item
        return null
    }

    readonly property Item wanted: mouse.hovered ? buttonAt(mouse.point.position.x, mouse.point.position.y) : focused()
    onWantedChanged: {
        if (!wanted) { // the mouse may be on its way to the card, to read it with a magnifier
            wait.stop()
            leave.restart()
            return
        }
        leave.stop()
        if (wanted === target) return
        dismissed = false
        // Going along the bar with a card open shows the next one sooner.
        wait.interval = card.visible ? 150 : Theme.tipDelay
        target = null
        wait.restart()
    }

    HoverHandler { id: mouse; parent: help.bar }
    Timer { id: wait; onTriggered: help.target = help.wanted }
    Timer { id: leave; interval: 200; onTriggered: if (!onCard.hovered) help.target = null }
    Connections {
        target: help.wanted
        ignoreUnknownSignals: true
        function onPressed() { help.dismissed = true }
        function onClicked() { help.dismissed = true }
    }

    ToolTip {
        id: card
        parent: help.target ? help.target : help
        visible: help.target !== null && !help.dismissed && help.target.helpText.length > 0
        delay: 0
        timeout: -1
        margins: Theme.xs
        x: help.target && help.target.mirrored ? help.target.width - width : 0
        y: help.target ? help.target.height + Theme.xs : 0
        topPadding: Theme.sm
        bottomPadding: Theme.sm
        leftPadding: 10
        rightPadding: 10
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast } }
        background: TipSurface {}
        contentItem: Column {
            spacing: 6
            HoverHandler { id: onCard; onHoveredChanged: if (!hovered && !help.wanted) help.target = null }
            Row {
                spacing: 14
                Text {
                    id: title
                    text: help.target ? help.target.helpTitle || help.target.text : ""
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
                    font.weight: Font.DemiBold
                    color: Theme.ink
                }
                Text {
                    visible: text.length > 0
                    text: help.target && help.target.helpKeys ? I18n.ltr(help.target.helpKeys) : ""
                    font: title.font
                    color: Theme.ink
                }
            }
            Text {
                id: words
                width: Math.max(180, Math.min(implicitWidth, 240))
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.Wrap
                text: help.target ? help.target.helpText : ""
                font.family: I18n.uiFamily
                font.pixelSize: title.font.pixelSize
                color: Theme.ink
            }
        }
    }
}
