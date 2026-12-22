import QtQuick
import QtQuick.Controls.Basic

// A page of settings or text that scrolls up and down only.
ScrollView {
    id: view
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: AtlasScrollBar {
        parent: view
        x: view.mirrored ? 0 : view.width - width
        y: view.topPadding
        height: view.availableHeight
    }
}
