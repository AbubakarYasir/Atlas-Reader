pragma Singleton
import QtQuick

// Window-level UI state shared by views (not persisted).
QtObject {
    property bool readMode: false
    property bool fullScreen: false
    readonly property bool chromeHidden: readMode || fullScreen
    // Foxit's zoom list, for the ribbon and the status bar.
    readonly property var zoomLevels: [0.0833, 0.125, 0.25, 0.3333, 0.5, 0.6667, 0.75, 1, 1.25, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32, 64]
}
