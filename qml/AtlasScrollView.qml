import QtQuick
import QtQuick.Controls.Basic

// A page of settings or text that scrolls up and down only.
ScrollView {
    id: view
    contentWidth: availableWidth
    clip: true
    // The Tab key can go to something out of view: the page follows it. A click cannot, and must
    // not move what is under the mouse.
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: if (focused && focused.focusReason !== Qt.MouseFocusReason) reveal(focused)
    function reveal(item) {
        let inside = item.parent
        while (inside && inside !== contentItem.contentItem) inside = inside.parent
        if (!inside || item.height > contentItem.height) return
        const top = item.mapToItem(inside, 0, 0).y
        const bottom = top + item.height
        if (top < contentItem.contentY) contentItem.contentY = Math.max(0, top - Theme.md)
        else if (bottom > contentItem.contentY + contentItem.height)
            contentItem.contentY = Math.min(contentItem.contentHeight, bottom + Theme.md) - contentItem.height
    }

    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: AtlasScrollBar {
        parent: view
        x: view.mirrored ? 0 : view.width - width
        y: view.topPadding
        height: view.availableHeight
    }
}
