import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// First start (ADR-0011): offers to make Atlas the PDF reader and says that it keeps
// itself up to date. Shown once, unless the reader wants it again; everything in it is
// also in Preferences.
DialogWindow {
    id: dialog
    title: I18n.t("welcome.title")
    bodyWidth: 492
    closePolicy: Popup.CloseOnEscape
    onClosed: updates.checkIfDue()
    signal addFolderRequested()
    signal openRequested()

    body: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("welcome.title")
        spacing: Theme.md
        RowLayout {
            spacing: Theme.md
            Image {
                source: "assets/branding/atlas-reader-icon.png"
                // Qt does not scale a PNG's sourceSize with the display, so ask for real pixels.
                sourceSize.width: 40 * Screen.devicePixelRatio
                sourceSize.height: 40 * Screen.devicePixelRatio
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                Accessible.ignored: true
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("welcome.title")
                color: Theme.ink
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontHeading
            }
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("welcome.body")
            color: Theme.ink
            wrapMode: Text.WordWrap
        }
        Flow { // each name in its own script, for a reader who knows only that one
            Layout.fillWidth: true
            spacing: Theme.lg
            Accessible.role: Accessible.Grouping
            Accessible.name: I18n.t("prefs.languageGroup")
            Repeater {
                model: I18n.languages
                delegate: AtlasRadioButton {
                    required property var modelData
                    text: modelData.name
                    font.family: modelData.code === "ur" ? I18n.urduFamily : modelData.code === "ar" ? I18n.arabicFamily : I18n.systemFamily
                    checked: preferences.language === modelData.code
                    onClicked: preferences.language = modelData.code
                }
            }
        }
        FieldGroup {
            visible: atlasSystem.supported && atlasSystem.installed
            title: I18n.t("defaultApp.group")
            DefaultReaderCard { Layout.fillWidth: true }
        }
        AtlasCheckBox {
            Layout.fillWidth: true
            visible: atlasSystem.installed
            text: I18n.t("updates.auto")
            checked: preferences.updateCheckDays > 0 && preferences.installUpdates
            onToggled: {
                preferences.installUpdates = checked
                if (checked && preferences.updateCheckDays === 0) preferences.updateCheckDays = 3
            }
        }
        AtlasCheckBox {
            Layout.fillWidth: true
            text: I18n.t("question.notAgain")
            checked: !preferences.welcomeAgain
            onToggled: preferences.welcomeAgain = !checked
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { text: I18n.t("library.addFolder"); onClicked: { dialog.close(); dialog.addFolderRequested() } }
            AtlasButton { text: I18n.t("action.openPdf"); onClicked: { dialog.close(); dialog.openRequested() } }
            AtlasButton {
                id: startButton
                kind: "primary"
                text: I18n.t("welcome.start")
                onClicked: dialog.close()
            }
        }
    }
    // Seen is seen, also when Atlas is ended from outside while it is open.
    onOpened: { preferences.welcomeShown = true; startButton.forceActiveFocus() }
}
