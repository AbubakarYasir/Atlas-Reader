import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// One row for every Atlas menu: Foxit's density (measured 23 px rows at 100 %,
// docs/baselines/N5_UI_SIZE_COMPARISON.md) raised to the 24 px WCAG 2.2
// target minimum; rows grow with their text (Arabic, Urdu, large text) and
// never crop glyphs. Ignores Basic's fixed 40 px background minimum.
// "Command\tCtrl+X" puts the shortcut in its own column at the far edge.
MenuItem {
    id: control
    readonly property int tabAt: text.indexOf("\t")
    readonly property string label: tabAt < 0 ? text : text.slice(0, tabAt)
    readonly property string shortcut: tabAt < 0 ? "" : text.slice(tabAt + 1)
    // All rows of a menu start at the same place when one of them has a check mark.
    readonly property int checkColumn: checkable || (menu && menu.hasChecks === true) ? 16 + Theme.sm : 0
    readonly property int arrowColumn: subMenu ? 12 + Theme.sm : 0
    readonly property color rowColor: Theme.ink

    topPadding: Theme.xs
    bottomPadding: Theme.xs
    leftPadding: Theme.sm
    rightPadding: Theme.sm
    implicitHeight: Math.max(Theme.menuRowMinimum, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(Theme.menuMinimumWidth, implicitContentWidth + leftPadding + rightPadding)

    contentItem: Item {
        opacity: control.enabled ? 1 : 0.38
        implicitWidth: control.checkColumn + labelText.implicitWidth + control.arrowColumn
            + (keysText.text.length > 0 ? Theme.xl + keysText.implicitWidth : 0)
        implicitHeight: Math.max(labelText.implicitHeight, keysText.implicitHeight)
        Text {
            id: labelText
            readonly property real room: parent.width - control.checkColumn - control.arrowColumn
                - (keysText.text.length > 0 ? Theme.sm + keysText.implicitWidth : 0)
            width: Math.min(implicitWidth, room)
            x: control.mirrored ? parent.width - control.checkColumn - width : control.checkColumn
            anchors.verticalCenter: parent.verticalCenter
            text: control.label
            font: control.font
            color: control.rowColor
            elide: Text.ElideRight
        }
        Text {
            id: keysText
            x: control.mirrored ? 0 : parent.width - width
            anchors.verticalCenter: parent.verticalCenter
            text: control.shortcut
            font: control.font
            color: Theme.muted
        }
    }
    // A 16 px check mark (Basic's 28 px box made checkable rows taller).
    indicator: IconImage {
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        visible: control.checkable && control.checked
        opacity: control.enabled ? 1 : 0.38
        source: Theme.icon("checkmark")
        sourceSize.width: 16
        sourceSize.height: 16
        color: control.rowColor
    }
    arrow: IconImage {
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        visible: control.subMenu !== null
        source: Theme.icon(control.mirrored ? "chevron_left" : "chevron_right")
        sourceSize.width: 12
        sourceSize.height: 12
        color: control.rowColor
    }
    background: Rectangle {
        x: 1
        width: control.width - 2
        height: control.height
        color: control.highlighted && control.enabled ? Theme.hover : "transparent"
        border.width: Theme.highContrast && control.highlighted ? 1 : 0
        border.color: Theme.ink
    }
    // Explicit accessibility, so screen readers reach every command even before
    // Qt Quick Controls registers its own role (a11y dump).
    Accessible.role: Accessible.MenuItem
    Accessible.name: label
    Accessible.description: shortcut
    Accessible.checkable: checkable
    Accessible.checked: checked
    Accessible.focusable: true
    Accessible.onPressAction: if (enabled) { if (checkable) toggle(); triggered() }
}
