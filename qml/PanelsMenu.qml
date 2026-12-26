import QtQuick
import QtQuick.Controls.Basic

// Navigation Panels menu: the ribbon, the page menu and a right-click on the rail.
AtlasMenu {
    title: I18n.t("panel.navigation")
    AtlasMenuItem { text: I18n.t("panel.show") + "\tF4"; applies: preferences.navPanel === ""; onTriggered: preferences.navPanel = AppState.lastPanel }
    AtlasMenuSeparator {}
    AtlasMenuItem { text: I18n.t("panel.bookmarks"); choice: true; on: preferences.navPanel === "bookmarks"; onTriggered: preferences.navPanel = on ? "" : "bookmarks" }
    AtlasMenuItem { text: I18n.t("panel.pages"); choice: true; on: preferences.navPanel === "pages"; onTriggered: preferences.navPanel = on ? "" : "pages" }
    AtlasMenuItem { text: I18n.t("panel.comments"); choice: true; on: preferences.navPanel === "comments"; onTriggered: preferences.navPanel = on ? "" : "comments" }
    AtlasMenuItem { text: I18n.t("panel.signatures"); choice: true; on: preferences.navPanel === "signatures"; onTriggered: preferences.navPanel = on ? "" : "signatures" }
    AtlasMenuSeparator {}
    AtlasMenuItem {
        text: I18n.t("panel.reset")
        onTriggered: { preferences.navPanel = "bookmarks"; preferences.navPanelWidth = 240; preferences.rightPanelWidth = 300; preferences.rightPanel = "" }
    }
    AtlasMenuItem { text: I18n.t("panel.hide") + "\tF4"; applies: preferences.navPanel !== ""; onTriggered: preferences.navPanel = "" }
}
