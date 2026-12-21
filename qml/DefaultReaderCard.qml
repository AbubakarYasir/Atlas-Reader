import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Default PDF reader (ADR-0011), in the welcome dialog and Preferences →
// General. Windows lets only the user choose: the button opens Settings at
// Atlas's Default-apps page, where one click confirms it.
ColumnLayout {
    id: card
    visible: atlasSystem.supported
    spacing: Theme.sm

    readonly property bool canSet: atlasSystem.installed && !atlasSystem.defaultPdfReader

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.sm
        IconImage {
            // The tick means "Atlas opens your PDFs"; a copy that is not installed
            // cannot claim that, even when an installed copy is the default.
            readonly property bool isDefault: atlasSystem.installed && atlasSystem.defaultPdfReader
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 2
            source: Theme.icon(isDefault ? "checkmark" : "info")
            sourceSize.width: 16
            sourceSize.height: 16
            color: isDefault ? Theme.accent : Theme.muted
            Accessible.ignored: true
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            color: Theme.ink
            text: !atlasSystem.installed ? I18n.t("defaultApp.portable")
                : atlasSystem.defaultPdfReader ? I18n.t("defaultApp.isDefault")
                : I18n.t("defaultApp.notDefault")
        }
    }
    AtlasButton {
        visible: card.canSet
        kind: "primary"
        iconName: "star"
        text: I18n.t("defaultApp.set")
        onClicked: atlasSystem.openDefaultAppsSettings()
    }
    Label {
        visible: card.canSet
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        wrapMode: Text.WordWrap
        color: Theme.muted
        text: I18n.t("defaultApp.hint")
    }
}
