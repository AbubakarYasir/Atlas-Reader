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
    // A right-click menu leaves out what cannot be done here; greyed rows are for
    // commands that are only waiting for something, as in the ribbon's menus.
    property bool applies: subMenu ? subMenu.applies !== false : true
    // A row with a mark. The state is Atlas's own, so a click never changes the mark by itself.
    property bool choice: false
    property bool on: false
    property string iconName: subMenu ? subMenu.iconName || "" : ""
    // All rows of a menu start at the same place when one of them has an icon or a check mark.
    readonly property int checkColumn: menu && menu.hasGutter === true ? Theme.menuGutter : 0
    readonly property int arrowColumn: subMenu ? 12 + Theme.sm : 0
    readonly property color rowColor: Theme.ink

    onTriggered: if (!subMenu && menu && menu.ran) menu.ran()

    font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
    visible: applies
    height: applies ? implicitHeight : 0
    activeFocusOnTab: applies // the arrow keys pass over a row that is left out
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    leftPadding: Theme.sm
    rightPadding: Theme.sm
    implicitHeight: Math.max(Theme.menuRowMinimum, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(Theme.menuMinimumWidth, implicitContentWidth + leftPadding + rightPadding)

    contentItem: Item {
        opacity: control.enabled ? 1 : Theme.greyed
        implicitWidth: control.checkColumn + labelText.implicitWidth + control.arrowColumn
            + (keysText.text.length > 0 ? Theme.xxl + keysText.implicitWidth : 0)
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
    // The icon, or the check mark on a tinted square when the row is on.
    indicator: Rectangle {
        readonly property bool marked: control.choice && control.on
        implicitWidth: 20
        implicitHeight: 20
        x: control.mirrored ? control.width - width - Theme.xs : Theme.xs
        y: (control.height - height) / 2
        visible: marked || control.iconName.length > 0
        opacity: control.enabled ? 1 : Theme.greyed
        radius: Theme.radiusSmall
        color: marked && !Theme.highContrast ? (Theme.dark ? Theme.menuLine : Theme.pressed) : "transparent"
        IconImage {
            anchors.centerIn: parent
            source: parent.marked ? Theme.icon("checkmark") : control.iconName.length > 0 ? Theme.icon(control.iconName) : ""
            mirror: control.mirrored && !parent.marked && Theme.turnsRound(control.iconName)
            sourceSize.width: 16
            sourceSize.height: 16
            color: control.rowColor
        }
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
        radius: Theme.radiusSmall
        color: control.highlighted && control.enabled ? Theme.hover : "transparent"
        border.width: Theme.highContrast && control.highlighted ? 1 : 0
        border.color: Theme.ink
    }
    // Explicit accessibility, so screen readers reach every command even before
    // Qt Quick Controls registers its own role (a11y dump).
    Accessible.role: Accessible.MenuItem
    Accessible.name: label
    Accessible.description: shortcut
    Accessible.checkable: choice
    Accessible.checked: on
    Accessible.focusable: true
    Accessible.onPressAction: if (enabled) triggered()
}
