import QtQuick
import QtQuick.Controls.Basic

// Navigation Panels menu: the ribbon, the page menu and a right-click on the rail.
AtlasMenu {
    title: I18n.t("panel.navigation")
    AtlasMenuItem { text: I18n.t("panel.show") + "\tF4"; applies: preferences.navPanel === ""; onTriggered: preferences.navPanel = "bookmarks" }
    AtlasMenuSeparator {}
    AtlasMenuItem { text: I18n.t("panel.bookmarks"); checkable: true; checked: preferences.navPanel === "bookmarks"; onTriggered: preferences.navPanel = checked ? "bookmarks" : "" }
    AtlasMenuItem { text: I18n.t("panel.pages"); checkable: true; checked: preferences.navPanel === "pages"; onTriggered: preferences.navPanel = checked ? "pages" : "" }
    AtlasMenuItem { text: I18n.t("panel.comments"); checkable: true; checked: preferences.navPanel === "comments"; onTriggered: preferences.navPanel = checked ? "comments" : "" }
    AtlasMenuItem { text: I18n.t("panel.signatures"); checkable: true; checked: preferences.navPanel === "signatures"; onTriggered: preferences.navPanel = checked ? "signatures" : "" }
    AtlasMenuSeparator {}
    AtlasMenuItem {
        text: I18n.t("panel.reset")
        onTriggered: { preferences.navPanel = "bookmarks"; preferences.navPanelWidth = 240; preferences.rightPanel = "" }
    }
    AtlasMenuItem { text: I18n.t("panel.hide") + "\tF4"; applies: preferences.navPanel !== ""; onTriggered: preferences.navPanel = "" }
}
