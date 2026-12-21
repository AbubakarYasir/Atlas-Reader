import QtQuick
import QtQuick.Controls.Basic

// Every Atlas menu: as wide as its longest command, never taller than the
// window (it scrolls instead), with one text column for all rows.
Menu {
    id: menu
    readonly property bool hasChecks: {
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.checkable === true) return true
        }
        return false
    }
    margins: Theme.sm
    height: Math.min(implicitHeight, Math.max(Theme.menuRowMinimum,
        (list.Window.window ? list.Window.window.height : implicitHeight) - 2 * margins))
    width: {
        let widest = 0
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.visible) widest = Math.max(widest, item.implicitWidth)
        }
        return Math.min(Math.max(Theme.menuMinimumWidth, widest + leftPadding + rightPadding + Theme.sm), Theme.menuMaximumWidth)
    }
    delegate: AtlasMenuItem {} // rows that open a submenu
    contentItem: ListView {
        id: list
        implicitHeight: contentHeight
        model: menu.contentModel
        currentIndex: menu.currentIndex
        clip: true
        interactive: contentHeight > height
        ScrollBar.vertical: ScrollBar {
            policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            active: list.contentHeight > list.height
            contentItem: Rectangle {
                implicitWidth: Theme.xs
                implicitHeight: Theme.xs
                radius: Theme.radiusSmall
                color: Theme.muted
            }
        }
    }
}
