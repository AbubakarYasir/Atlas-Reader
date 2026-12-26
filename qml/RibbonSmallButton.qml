import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Small ribbon command (Foxit: a drawing of about 17 px, stacked two to a
// column). The label shows in the help card and is the accessible name.
AbstractButton {
    id: control

    property string iconName: ""
    property string shortcutHint: ""
    // The state is Atlas's own (a tool, a panel, a setting), so a click never changes the
    // mark by itself. Qt's checked would, and the mark of an active tool then went out.
    property bool choice: false
    property bool on: false
    property string help: "" // for the help card
    readonly property string helpText: help
    readonly property string helpKeys: shortcutHint

    implicitWidth: 30 + (Theme.touch ? 8 : 0)
    implicitHeight: 30 + (Theme.touch ? 8 : 0)
    hoverEnabled: true
    focusPolicy: Qt.TabFocus // a click leaves the keyboard on the page
    // A bar that wants to know when one of its commands has run has commandRun().
    function told() { for (let up = parent; up; up = up.parent) if (up.commandRun) { up.commandRun(); return } }
    onClicked: told()
    function press(event) { if (!event.isAutoRepeat) clicked() }
    Keys.onReturnPressed: event => press(event)
    Keys.onEnterPressed: event => press(event)
    Accessible.role: choice ? Accessible.CheckBox : Accessible.Button
    Accessible.name: text
    Accessible.checkable: choice
    Accessible.checked: on
    Accessible.description: help.length > 0 && shortcutHint.length > 0 ? help + ". " + shortcutHint : help + shortcutHint

    background: Rectangle {
        radius: Theme.radiusSmall
        color: !control.enabled ? "transparent"
            : control.down || control.on ? Theme.pressed
            : control.hovered ? Theme.hover : "transparent"
        border.width: Theme.markWidth(control.visualFocus, control.on, control.hovered)
        border.color: Theme.markColor(control.visualFocus)
    }
    contentItem: Item {
        IconImage {
            anchors.centerIn: parent
            source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            mirror: control.mirrored && Theme.turnsRound(control.iconName)
            sourceSize.width: 20
            sourceSize.height: 20
            color: !control.enabled ? Qt.alpha(Theme.ink, Theme.greyed) : control.on ? Theme.accent : Theme.ink
        }
    }
}
