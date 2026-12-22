import QtQuick

// The search in the book in front, for the Find bar and the Search panel. Its results are
// one list: bookmarks and comments first, then the text down the book.
QtObject {
    id: search

    required property var view      // ReaderViewport
    required property var bookmarks // BookmarkModel
    required property var comments  // CommentsModel

    signal bookmarkChosen(var found)
    signal commentChosen(string id)
    signal wrapped(bool toStart)

    readonly property int extras: view.searchExtras.length
    property int extra: -1 // the bookmark or comment last shown
    readonly property int shown: extra >= 0 ? extra : view.searchIndex >= 0 ? view.searchIndex + extras : -1
    readonly property int found: view.searchHits.length + extras
    readonly property bool canLook: preferences.searchText || preferences.searchBookmarks || preferences.searchComments
    property bool stopped: false

    function find(words, flags) {
        view.find(words, flags)
        gather()
        if (!preferences.searchText && extras > 0) show(0)
    }
    function findTyped(words, flags) {
        view.findTyped(words, flags)
        gather()
    }
    function gather() {
        const how = [view.searchQuery, view.searchFlags]
        extra = -1
        stopped = false
        view.searchExtras = (preferences.searchBookmarks ? bookmarks.searchBookmarks(...how) : [])
            .concat(preferences.searchComments ? comments.searchComments(...how) : [])
    }
    function stop() {
        view.stopSearch()
        stopped = true
    }
    function show(index) {
        if (index < 0 || index >= found) return
        if (index >= extras) { extra = -1; view.showSearchHit(index - extras); return }
        const one = view.searchExtras[index]
        extra = index
        if (one.source === "bookmark") bookmarkChosen(one)
        else commentChosen(one.id)
    }
    function step(by) {
        if (extras === 0) {
            if (by > 0) view.findNext()
            else view.findPrevious()
            return
        }
        const next = shown < 0 && by < 0 ? found - 1 : shown + by
        if (!view.searching && found > 1 && (next < 0 || next >= found)) wrapped(next >= found)
        show((next + found) % found)
    }
}
