import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// First start (ADR-0011): offers to make Atlas the PDF reader and to check for
// updates automatically. Shown once; both stay in Preferences → General.
Popup {
    id: dialog
    modal: true
    focus: true
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 3) : 0
    width: Math.min(480, (parent ? parent.width : 520) - 40)
    padding: Theme.xl
    closePolicy: Popup.CloseOnEscape
    onClosed: preferences.welcomeShown = true

    background: Rectangle { color: Theme.raised; radius: Theme.radiusSurface; border.color: Theme.chromeLine }

    contentItem: ColumnLayout {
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
        AtlasCheckBox {
            Layout.fillWidth: true
            text: I18n.t("updates.auto")
            checked: preferences.autoCheckUpdates
            onToggled: preferences.autoCheckUpdates = checked
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("updates.autoHint")
            color: Theme.muted
            wrapMode: Text.WordWrap
            font.pixelSize: Math.round(12 * I18n.sizeScale)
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
