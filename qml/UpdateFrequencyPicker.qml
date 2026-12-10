import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// How often Atlas looks for a new version by itself (ADR-0011). One choice,
// shown the same way on first start and in Preferences → General.
ColumnLayout {
    id: picker
    spacing: Theme.sm
    property var target: preferences   // or the Preferences window's unsaved copy
    property bool showLabel: true
    readonly property var choices: [
        { days: 1, key: "updates.every1" },
        { days: 3, key: "updates.every3" },
        { days: 7, key: "updates.every7" },
        { days: 0, key: "updates.never" }
    ]
    Accessible.role: Accessible.Grouping
    Accessible.name: I18n.t("updates.frequency")

    Label {
        visible: picker.showLabel
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        text: I18n.t("updates.frequency")
        color: Theme.ink
        font.family: I18n.uiFamily
        wrapMode: Text.WordWrap
    }
    Flow {
        Layout.fillWidth: true
        spacing: Theme.lg
        Repeater {
            model: picker.choices
            AtlasRadioButton {
                required property var modelData
                text: I18n.t(modelData.key)
                checked: picker.target.updateCheckDays === modelData.days
                onClicked: picker.target.updateCheckDays = modelData.days
            }
        }
    }
    Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        text: picker.target.updateCheckDays === 0 ? I18n.t("updates.neverHint") : I18n.t("updates.autoHint")
        color: Theme.muted
        wrapMode: Text.WordWrap
        font.family: I18n.uiFamily
        font.pixelSize: Math.round(12 * I18n.sizeScale)
    }
}
