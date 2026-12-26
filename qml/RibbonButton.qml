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
    // The state is Atlas's own (a tool, a panel, a setting), so a click never changes the
    // mark by itself. Qt's checked would, and the mark of an active tool then went out.
    property bool choice: false
    property bool on: false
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

    // A bar that wants to know when one of its commands has run has commandRun().
    function told() { for (let up = parent; up; up = up.parent) if (up.commandRun) { up.commandRun(); return } }
    function press(event) {
        if (event.isAutoRepeat) return
        if (!split) { clicked(); return }
        told()
        run()
    }
    Connections { target: control.menu; function onRan() { if (control.menu.parent === control) control.told() } }
    function openMenu() {
        if (open) { menu.close(); return }
        // Pressing the button again must close the menu, not close it and open it anew.
        menu.closePolicy = Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        menu.draw()
        menu.popup(control, mirrored ? width - menu.width : 0, height)
    }

    implicitHeight: Theme.ribbonHeight
    implicitWidth: Math.max(42, Math.max(line1.implicitWidth, line2.visible ? line2.implicitWidth : 0) + 16)
    hoverEnabled: true
    // A click leaves the keyboard on the page, as in Foxit: arrows and Esc keep working there.
    focusPolicy: Qt.TabFocus
    Accessible.checkable: choice
    Accessible.checked: on
    Accessible.role: split ? Accessible.ButtonDropDown : hasMenu ? Accessible.ButtonMenu : Accessible.Button
    Accessible.name: text
    Accessible.description: [help, shortcutHint, split ? I18n.t("ribbon.menuKey") : ""].filter(words => words.length > 0).join(". ")

    HoverHandler { id: mouse }
    Keys.onReturnPressed: event => press(event)
    Keys.onEnterPressed: event => press(event)
    Keys.onDownPressed: event => { if (hasMenu) openMenu(); else event.accepted = false }

    onClicked: {
        if (hasMenu && (!split || pressY >= splitY)) { openMenu(); return }
        told()
        if (split) run()
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusControl
            color: !control.enabled ? "transparent"
                : control.on || control.open || (control.down && !control.split) ? Theme.pressed
                : control.hovered && !control.split ? Theme.hover : "transparent"
            border.width: Theme.highContrast || control.visualFocus
                ? Theme.markWidth(control.visualFocus, control.on || control.open, control.hovered)
                : control.split && control.hovered && !control.open ? 1 : 0
            border.color: Theme.highContrast || control.visualFocus ? Theme.markColor(control.visualFocus) : Theme.line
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
            color: control.down || control.on ? Theme.pressed : Theme.hover
        }
    }

    contentItem: Item {
        IconImage {
            id: glyph
            anchors.horizontalCenter: parent.horizontalCenter
            y: 3   // Fluent icons keep a tenth free all round: 24 px of drawing, 6 px from the top, as in Foxit
            source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            mirror: control.mirrored && Theme.turnsRound(control.iconName)
            sourceSize.width: 30
            sourceSize.height: 30
            color: control.enabled ? Theme.ink : Qt.alpha(Theme.ink, Theme.greyed)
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
                    color: control.enabled ? Theme.ink : Qt.alpha(Theme.ink, Theme.greyed)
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
