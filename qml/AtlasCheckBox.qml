import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Check box drawn with Theme tokens so the box is visible in every skin.
CheckBox {
    id: control
    font.family: I18n.uiFamily
    hoverEnabled: true
    horizontalPadding: 0
    // Foxit and Windows option rows are about 24 px: 2 px above and below the
    // text line, never under the 24 px target (40 px in touch mode).
    topPadding: Theme.touch ? 10 : 2
    bottomPadding: Theme.touch ? 10 : 2
    implicitHeight: Math.max(Theme.touch ? 40 : 24, implicitContentHeight + topPadding + bottomPadding)
    spacing: Theme.sm
    // Explicit, so screen readers find it even before Qt Quick Controls
    // registers its own accessibility role (found by the a11y dump).
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.checkStateMixed: checkState === Qt.PartiallyChecked
    Accessible.focusable: true
    // toggle() alone sends neither signal, so pages waiting for one missed the change.
    function press() { if (enabled) { toggle(); toggled(); clicked() } }
    Accessible.onToggleAction: press()
    Accessible.onPressAction: press()

    indicator: Rectangle {
        implicitWidth: 16
        implicitHeight: 16
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: Theme.radiusSmall
        opacity: control.enabled ? 1 : Theme.greyed
        color: control.checked ? (control.down ? Qt.darker(Theme.accent, 1.15) : Theme.accent)
            : control.down ? Theme.pressed : Theme.raised
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.focusRing : control.checked ? Theme.accent
            : control.hovered ? Theme.ink : Theme.controlBorder
        IconImage {
            anchors.centerIn: parent
            visible: control.checked
            source: Theme.icon("checkmark")
            sourceSize.width: 14
            sourceSize.height: 14
            color: Theme.accentText
        }
        Rectangle { // some of what it stands for
            anchors.centerIn: parent
            visible: control.checkState === Qt.PartiallyChecked
            width: 8; height: 8
            radius: 1
            color: Theme.accent
        }
    }
    contentItem: Text {
        leftPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
        rightPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? Theme.ink : Theme.muted
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignLeft
        wrapMode: Text.WordWrap
    }
}
