import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// First start (ADR-0011): offers to make Atlas the PDF reader and asks how
// often to look for updates. Shown once; both stay in Preferences → General.
DialogWindow {
    id: dialog
    title: I18n.t("welcome.title")
    bodyWidth: 492
    closePolicy: Popup.CloseOnEscape
    onClosed: { preferences.welcomeShown = true; updates.checkIfDue() }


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
        FieldGroup {
            visible: atlasSystem.supported
            title: I18n.t("defaultApp.group")
            DefaultReaderCard { Layout.fillWidth: true }
        }
        FieldGroup {
            title: I18n.t("prefs.updates")
            UpdateFrequencyPicker { Layout.fillWidth: true; showLabel: false }
        }
        AtlasButton {
            id: startButton
            Layout.alignment: Qt.AlignRight
            kind: "primary"
            text: I18n.t("welcome.start")
            onClicked: dialog.close()
        }
    }
    onOpened: startButton.forceActiveFocus()
}
