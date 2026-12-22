import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Skins (Foxit File > Skins): mode Light / Dark / Use system setting, and for
// Light mode a Classic or Colourful title bar with a theme colour. `target`
// is what the choices change: the live preferences (File > Skins applies at
// once) or the Preferences window's unsaved copy (applied with OK or Apply).
ColumnLayout {
    id: panel
    property bool showTitle: false
    property var target: preferences
    readonly property bool targetDark: target.themeMode === "dark"
        || (target.themeMode === "system" && Application.styleHints.colorScheme === Qt.Dark)
    spacing: Theme.lg

    Label {
        visible: panel.showTitle
        text: I18n.t("backstage.skins")
        color: Theme.ink
        font.pixelSize: Theme.fontTitle
        Layout.bottomMargin: Theme.sm
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        SettingsHeading { text: I18n.t("skins.mode") }
        ColumnLayout {
            spacing: 2
            Repeater {
                model: [
                    { mode: "light", key: "skins.light" },
                    { mode: "dark", key: "skins.dark" },
                    { mode: "system", key: "skins.system" }
                ]
                delegate: AtlasRadioButton {
                    required property var modelData
                    text: I18n.t(modelData.key)
                    checked: panel.target.themeMode === modelData.mode
                    onClicked: panel.target.themeMode = modelData.mode
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        SettingsHeading { text: I18n.t("skins.lightTheme") }
        ColumnLayout {
            enabled: !panel.targetDark
            Layout.fillWidth: true
            spacing: 2
            AtlasRadioButton {
                text: I18n.t("skins.classic")
                checked: panel.target.skin === "classic"
                onClicked: panel.target.skin = "classic"
            }
            AtlasRadioButton {
                id: colorfulButton
                text: I18n.t("skins.colorful")
                checked: panel.target.skin === "colorful"
                onClicked: panel.target.skin = "colorful"
            }
            Label {
                Layout.topMargin: Theme.xs
                text: I18n.t("skins.themeColor")
                color: Theme.muted
            }
            Flow {
                Layout.fillWidth: true
                spacing: Theme.sm
                Repeater {
                    model: Theme.themeColors.length
                    delegate: AbstractButton {
                        id: swatch
                        required property int index
                        width: Theme.iconButton
                        height: Theme.iconButton
                        enabled: panel.target.skin === "colorful"
                        readonly property bool on: panel.target.themeColor === index
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: I18n.t("skins.color." + Theme.themeColorNames[index])
                        Accessible.checked: on
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: I18n.t("skins.color." + Theme.themeColorNames[index])
                        onClicked: panel.target.themeColor = index
                        background: Rectangle {
                            radius: width / 2
                            color: Theme.themeColors[swatch.index]
                            opacity: swatch.enabled ? 1 : 0.35
                            // As in Foxit, a white tick marks the chosen colour; an ink
                            // border was invisible on the near-black default.
                            IconImage {
                                anchors.centerIn: parent
                                visible: swatch.on
                                source: Theme.icon("checkmark")
                                sourceSize.width: 18
                                sourceSize.height: 18
                                color: Theme.themeColorTick
                            }
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                radius: width / 2
                                visible: swatch.visualFocus
                                color: "transparent"
                                border.width: 2
                                border.color: Theme.focusRing
                            }
                        }
                    }
                }
            }
        }
    }
}
