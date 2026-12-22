import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Icon-only button. `text` is required: it becomes the tooltip and the
// accessible name, so no icon is ever unlabeled. docs/DESIGN.md §5.
Button {
    id: control

    property string iconName: ""
    property bool mirrorIcon: false // for one that Theme.turnsRound() does not name
    property string shortcutHint: ""
    // The state is Atlas's own (a tool, a panel, a setting), so a click never changes the
    // mark by itself. Qt's checked would, and the mark of an active tool then went out.
    property bool choice: false
    property bool on: false
    property string help: "" // for the help card of the title bar and the ribbon
    readonly property string helpText: help
    readonly property string helpKeys: shortcutHint
    property int iconSize: Theme.iconSize
    property color iconColor: Theme.ink
    property color hoverColor: Theme.hover
    property int cornerRadius: Theme.radiusControl

    implicitWidth: Theme.iconButton
    implicitHeight: Theme.iconButton
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.TabFocus // a click leaves the keyboard on the page
    function press(event) { if (!event.isAutoRepeat) clicked() }
    Keys.onReturnPressed: event => press(event)
    Keys.onEnterPressed: event => press(event)
    display: AbstractButton.IconOnly
    Accessible.name: text
    Accessible.checkable: choice
    Accessible.checked: on
    Accessible.description: help.length > 0 && shortcutHint.length > 0 ? help + ". " + shortcutHint : help + shortcutHint

    // Once pressed, its tip stays away until the pointer comes again: it lay over the menu that opened.
    property bool used: false
    onClicked: used = true
    onHoveredChanged: used = false
    onVisualFocusChanged: used = false
    ToolTip.visible: (hovered || visualFocus) && !used && text.length > 0 && help.length === 0
    ToolTip.delay: Theme.tipDelay
    ToolTip.text: shortcutHint.length > 0 ? text + "  (" + shortcutHint + ")" : text

    contentItem: IconImage {
        source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
        sourceSize.width: control.iconSize
        sourceSize.height: control.iconSize
        fillMode: Image.Pad
        color: !control.enabled ? Qt.alpha(control.iconColor, Theme.greyed)
            : control.on ? Theme.accent : control.iconColor
        mirror: control.mirrored && (control.mirrorIcon || Theme.turnsRound(control.iconName))
    }

    background: Rectangle {
        radius: control.cornerRadius
        color: control.down ? Qt.darker(control.hoverColor, 1.08)
            : control.on ? Theme.selectedRow
            : control.hovered ? control.hoverColor : "transparent"
        border.width: Theme.markWidth(control.visualFocus, control.on, control.hovered)
        border.color: Theme.highContrast ? Theme.markColor(control.visualFocus) : control.iconColor
        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }
}
