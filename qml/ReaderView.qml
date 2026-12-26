import QtQuick

// Reader: one workspace per open document; the tabs themselves live in the
// shared DocumentTabBar (Library is the first tab, as Foxit's Start tab).
Item {
    id: reader

    readonly property var currentTab: tabStack.currentTab

    signal linkConfirmRequested(string url)
    signal unstoredCloseRequested(var tab)
    signal toastRequested(string text)
    signal commandRequested(string command)
    signal problemReported(string text)
    signal problemSolved(string text)
    signal saveCloseRequested(var tab)
    signal tabRemoved(var tab)

    // Ctrl+Tab goes round every tab, the Library (index -1) among them.
    function cycleTab(step) {
        const places = tabRepeater.count + 1
        const next = (readerController.activeIndex + 1 + step + places) % places - 1
        if (next < 0) readerController.showLibrary()
        else readerController.activeIndex = next
    }

    Item {
        id: tabStack
        anchors.fill: parent
        property var currentTab: null

        Repeater {
            id: tabRepeater
            model: readerController
            onItemRemoved: (index, item) => reader.tabRemoved(item)
            delegate: ReaderTab {
                anchors.fill: parent
                visible: index === readerController.activeIndex
                onVisibleChanged: if (visible) tabStack.currentTab = this
                Component.onCompleted: {
                    if (visible) tabStack.currentTab = this
                    if (ready) noteOpened()
                }
                onReadyChanged: if (ready) noteOpened()
                // A book that came back by itself at the start was not opened again.
                function noteOpened() { if (!readerController.wasRestored(sessionId)) preferences.addRecentFile(sourcePath) }
                onCommandRequested: (command) => reader.commandRequested(command)
                onLinkConfirmRequested: (url) => reader.linkConfirmRequested(url)
                onUnstoredCloseRequested: (tab) => reader.unstoredCloseRequested(tab)
                onSaveCloseRequested: (tab) => reader.saveCloseRequested(tab)
                onToastRequested: (text) => reader.toastRequested(text)
                onProblemReported: (text) => reader.problemReported(text)
                onProblemSolved: (text) => reader.problemSolved(text)
            }
        }
    }
}
