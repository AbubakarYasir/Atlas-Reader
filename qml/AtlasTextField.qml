import QtQuick
import QtQuick.Controls.Basic

// Text field: accepts any language. Direction follows the content, not the UI.
TextField {
    id: control

    property bool wrong: false // what was typed is refused: the edge says so, the text beside it says why

    ContextMenu.menu: AtlasTextMenu { editor: control }
    readonly property bool compact: Window.window?.compact === true // in a window of its own
    implicitHeight: compact ? Theme.dialogControlHeight : Theme.controlHeight
    leftPadding: compact ? Theme.sm : Theme.md
    rightPadding: leftPadding
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    hoverEnabled: true
    color: enabled ? Theme.ink : Theme.muted
    placeholderTextColor: Theme.muted
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.family: I18n.uiFamily
    font.pixelSize: compact ? Window.window.font.pixelSize : Theme.fontBody

    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled ? Theme.raised : Theme.panel
        border.width: control.wrong ? 2 : control.activeFocus ? Theme.fieldFocusLine : 1
        border.color: control.wrong ? Theme.danger : !control.enabled ? Theme.line : control.activeFocus ? Theme.focusRing
            : control.hovered ? Theme.ink : Theme.controlBorder
    }
}
