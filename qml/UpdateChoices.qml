import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// What Atlas does about new versions (ADR-0011), as in Foxit's Preferences → Updater:
// installs them, downloads them and waits, or does not look.
ColumnLayout {
    id: choices
    property var target: preferences   // or the Preferences window's unsaved copy
    spacing: Theme.sm

    function look() { if (target.updateCheckDays === 0) target.updateCheckDays = 3 }

    AtlasRadioButton {
        Layout.fillWidth: true
        text: I18n.t("updates.auto")
        checked: choices.target.updateCheckDays > 0 && choices.target.installUpdates
        onClicked: { choices.look(); choices.target.installUpdates = true }
    }
    AtlasRadioButton {
        Layout.fillWidth: true
        text: I18n.t("updates.wait")
        checked: choices.target.updateCheckDays > 0 && !choices.target.installUpdates
        onClicked: { choices.look(); choices.target.installUpdates = false }
    }
    AtlasRadioButton {
        Layout.fillWidth: true
        text: I18n.t("updates.never")
        checked: choices.target.updateCheckDays === 0
        onClicked: choices.target.updateCheckDays = 0
    }
    RowLayout {
        Layout.topMargin: Theme.xs
        spacing: Theme.sm
        enabled: choices.target.updateCheckDays > 0
        Label {
            text: I18n.t("updates.howOften")
            color: parent.enabled ? Theme.ink : Theme.muted
        }
        AtlasComboBox {
            Layout.preferredWidth: 160
            name: I18n.t("updates.howOften")
            model: [
                { value: 1, label: I18n.t("updates.every1") },
                { value: 3, label: I18n.t("updates.every3") },
                { value: 7, label: I18n.t("updates.every7") }
            ]
            value: choices.target.updateCheckDays || 3
            onChosen: (days) => choices.target.updateCheckDays = days
        }
    }
    Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        text: I18n.t(choices.target.updateCheckDays === 0 ? "updates.neverHint"
                     : atlasSystem.allUsers && choices.target.installUpdates ? "updates.adminHint" : "updates.autoHint")
        color: Theme.muted
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontCaption
    }
}
