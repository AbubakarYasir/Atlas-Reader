import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// One choice of a row in the Format panel: a width, a pattern, bold, an alignment.
// `text` is its tooltip and its accessible name.
AbstractButton {
    id: control
    property bool on: false
    property bool single: true          // one of a group; false: on or off by itself
    readonly property bool inGroup: single
    property string iconName: ""
    default property alias content: holder.data

    implicitWidth: Theme.touch ? 40 : 28
    implicitHeight: Theme.touch ? 36 : 28
    hoverEnabled: true
    Accessible.role: single ? Accessible.RadioButton : Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: on
    focusPolicy: !single || AppState.groupStop(control) ? Qt.StrongFocus : Qt.ClickFocus
    Keys.onPressed: (event) => AppState.groupKey(control, event, control.mirrored)
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    ToolTip.visible: hovered || visualFocus
    ToolTip.delay: Theme.tipDelay
    ToolTip.text: text
    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.on ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        border.width: control.visualFocus || control.on && Theme.highContrast ? 2 : control.on ? 1 : 0
        border.color: control.visualFocus ? Theme.focusRing : Theme.controlBorder
    }
    contentItem: Item {
        id: holder
        IconImage {
            anchors.centerIn: parent
            visible: control.iconName.length > 0
            source: control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            sourceSize.width: 16
            sourceSize.height: 16
            color: Theme.ink
        }
    }
}
