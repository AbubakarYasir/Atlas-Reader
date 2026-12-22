import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Small ribbon command (Foxit: a drawing of about 17 px, stacked two to a
// column). The label shows in the help card and is the accessible name.
AbstractButton {
    id: control

    property string iconName: ""
    property string shortcutHint: ""
    property string help: "" // for the help card
    readonly property string helpText: help
    readonly property string helpKeys: shortcutHint

    implicitWidth: 30 + (Theme.touch ? 8 : 0)
    implicitHeight: 30 + (Theme.touch ? 8 : 0)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: checkable ? Accessible.CheckBox : Accessible.Button
    Accessible.name: text
    Accessible.checked: checked
    Accessible.description: help.length > 0 && shortcutHint.length > 0 ? help + ". " + shortcutHint : help + shortcutHint

    background: Rectangle {
        radius: Theme.radiusSmall
        color: !control.enabled ? "transparent"
            : control.down || control.checked ? Theme.pressed
            : control.hovered ? Theme.hover : "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: Theme.focusRing
    }
    contentItem: Item {
        IconImage {
            anchors.centerIn: parent
            source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            sourceSize.width: 20
            sourceSize.height: 20
            color: !control.enabled ? Qt.alpha(Theme.ink, 0.38) : control.checked ? Theme.accent : Theme.ink
        }
    }
}
