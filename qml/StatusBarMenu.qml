import QtQuick

// Show, hide by itself, or hide: the View Setting button and a right-click on the status bar.
AtlasMenu {
    title: I18n.t("cmd.statusBar")
    AtlasMenuItem { text: I18n.t("cmd.statusShow"); choice: true; on: preferences.statusBarMode === 0; onTriggered: preferences.statusBarMode = 0 }
    AtlasMenuItem { text: I18n.t("cmd.statusAuto"); choice: true; on: preferences.statusBarMode === 1; onTriggered: preferences.statusBarMode = 1 }
    AtlasMenuItem { text: I18n.t("cmd.statusHide"); choice: true; on: preferences.statusBarMode === 2; onTriggered: preferences.statusBarMode = 2 }
}
