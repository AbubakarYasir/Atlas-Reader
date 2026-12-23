import QtQuick
import QtQuick.Templates as T

// One row for every Atlas menu: Foxit's density (measured 23 px rows at 100 %,
// docs/baselines/N5_UI_SIZE_COMPARISON.md) raised to the 24 px WCAG 2.2
// target minimum; rows grow with their text (Arabic, Urdu, large text) and
// never crop glyphs.
// "Command\tCtrl+X" puts the shortcut in its own column at the far edge.
T.MenuItem {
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

    readonly property int barRoom: menu && menu.barRoom ? menu.barRoom : 0

    onTriggered: if (!subMenu && menu && menu.ran) menu.ran()

    font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
    visible: applies
    height: applies ? implicitHeight : 0
    activeFocusOnTab: applies // the arrow keys pass over a row that is left out
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    leftPadding: Theme.sm + (mirrored ? barRoom : 0)
    rightPadding: Theme.sm + (mirrored ? 0 : barRoom)
    implicitHeight: Math.max(Theme.menuRowMinimum, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(Theme.menuMinimumWidth, implicitContentWidth + leftPadding + rightPadding)

    // What a row looks like is made when its menu opens for the first time: Atlas has
    // hundreds of rows, and starting must not wait for menus nobody has opened.
    contentItem: Loader {
        active: control.menu !== null && control.menu.drawn === true
        sourceComponent: AtlasMenuRow { row: control }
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
