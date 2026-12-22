import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Large ribbon command (Foxit layout, FOXIT_PARITY §1): 24 px icon with 6 px
// top padding over a 12 px label of one or two lines; a small caret marks a menu.
// Two-word labels break onto two lines like Foxit ("Page Fit / Option" with the caret).
AbstractButton {
    id: control

    property string iconName: ""
    property Menu menu: null
    property string shortcutHint: ""
    property color swatch: "transparent"   // a tool's own colour, as a bar under the icon
    readonly property bool hasMenu: menu !== null

    // Break at the space nearest the middle so the button stays narrow.
    readonly property var lines: {
        const words = text.split(" ")
        if (words.length < 2) return [text, ""]
        let best = 1, bestDiff = 1e9
        for (let i = 1; i < words.length; ++i) {
            const a = words.slice(0, i).join(" ").length
            const b = words.slice(i).join(" ").length
            if (Math.abs(a - b) < bestDiff) { bestDiff = Math.abs(a - b); best = i }
        }
        return [words.slice(0, best).join(" "), words.slice(best).join(" ")]
    }

    // A split button (Foxit's Zoom, Page Fit, Rotate View, Drawing): the picture runs the
    // command, the words open the menu. The keyboard presses in the middle, which is the picture.
    property bool split: false
    readonly property real splitY: Math.max(36, height / 2 + 1)
    readonly property bool overWords: split && mouse.hovered && mouse.point.position.y >= splitY
    readonly property bool open: hasMenu && menu.visible && menu.parent === control
    signal run()

    // For the help card. The words half of a split button only opens its menu.
    property string help: ""
    property string helpTitle: ""
    property string helpKeys: shortcutHint
    readonly property string helpText: open || overWords ? "" : help

    function openMenu() {
        if (open) { menu.close(); return }
        // Pressing the button again must close the menu, not close it and open it anew.
        menu.closePolicy = Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        menu.popup(control, mirrored ? width - menu.width : 0, height)
    }

    implicitHeight: Theme.ribbonHeight
    implicitWidth: Math.max(42, Math.max(line1.implicitWidth, line2.visible ? line2.implicitWidth : 0) + 16)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: split ? Accessible.ButtonDropDown : hasMenu ? Accessible.ButtonMenu : Accessible.Button
    Accessible.name: text
    Accessible.description: help.length > 0 && shortcutHint.length > 0 ? help + ". " + shortcutHint : help + shortcutHint

    HoverHandler { id: mouse }
    Keys.onDownPressed: event => { if (hasMenu) openMenu(); else event.accepted = false }

    onClicked: {
        if (hasMenu && (!split || pressY >= splitY)) openMenu()
        else if (split) run()
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusControl
            color: !control.enabled ? "transparent"
                : control.checked || control.open || (control.down && !control.split) ? Theme.pressed
                : control.hovered && !control.split ? Theme.hover : "transparent"
            border.width: control.visualFocus ? 2 : control.split && control.hovered && !control.open ? 1 : 0
            border.color: control.visualFocus ? Theme.focusRing : Theme.line
        }
        Rectangle { // the half under the mouse
            visible: control.enabled && control.split && control.hovered && !control.open && !control.visualFocus
            x: 1
            y: control.overWords ? control.splitY : 1
            width: parent.width - 2
            height: control.overWords ? parent.height - control.splitY - 1 : control.splitY - 1
            topLeftRadius: control.overWords ? 0 : Theme.radiusControl - 1
            topRightRadius: topLeftRadius
            bottomLeftRadius: control.overWords ? Theme.radiusControl - 1 : 0
            bottomRightRadius: bottomLeftRadius
            color: control.down || control.checked ? Theme.pressed : Theme.hover
        }
    }

    contentItem: Item {
        IconImage {
            id: glyph
            anchors.horizontalCenter: parent.horizontalCenter
            y: 3   // Fluent icons keep a tenth free all round: 24 px of drawing, 6 px from the top, as in Foxit
            source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            sourceSize.width: 30
            sourceSize.height: 30
            color: control.enabled ? Theme.ink : Qt.alpha(Theme.ink, 0.38)
        }
        Rectangle {
            visible: control.swatch.a > 0 && control.enabled
            anchors.horizontalCenter: parent.horizontalCenter
            y: 30
            width: 24
            height: 4
            color: control.swatch
            border.width: 1
            border.color: Theme.controlBorder
        }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6 + 24 + 6
            spacing: -2
            Row {
                id: line1
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 4
                Text {
                    id: label1
                    text: control.lines[0]
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontCaption
                    color: control.enabled ? Theme.ink : Qt.alpha(Theme.ink, 0.38)
                }
                MenuCaret {
                    visible: control.hasMenu && control.lines[1].length === 0
                    anchors.verticalCenter: parent.verticalCenter
                    color: label1.color
                }
            }
            Row {
                id: line2
                anchors.horizontalCenter: parent.horizontalCenter
                visible: control.lines[1].length > 0
                spacing: 4
                Text {
                    text: control.lines[1]
                    font: label1.font
                    color: label1.color
                }
                MenuCaret {
                    visible: control.hasMenu
                    anchors.verticalCenter: parent.verticalCenter
                    color: label1.color
                }
            }
        }
    }
}
