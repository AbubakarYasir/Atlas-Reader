import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// First start (ADR-0011): offers to make Atlas the PDF reader and asks how
// often to look for updates. Shown once; both stay in Preferences → General.
DialogWindow {
    id: dialog
    title: I18n.t("welcome.title")
    bodyWidth: 492
    padding: Theme.xl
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
                sourceSize.width: 40
                sourceSize.height: 40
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
                font.pixelSize: Math.round(18 * I18n.sizeScale)
                font.weight: Font.DemiBold
            }
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("welcome.body")
            color: Theme.ink
            wrapMode: Text.WordWrap
        }
        Rectangle {
            visible: atlasSystem.supported
            Layout.fillWidth: true
            implicitHeight: readerCard.implicitHeight + Theme.md * 2
            radius: Theme.radiusControl
            color: Theme.accentSoft
            DefaultReaderCard {
                id: readerCard
                anchors.fill: parent
                anchors.margins: Theme.md
            }
        }
        UpdateFrequencyPicker { Layout.fillWidth: true }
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
