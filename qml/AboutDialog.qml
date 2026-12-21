import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Help > About Atlas Reader: version, what Atlas is, and licence notices.
DialogWindow {
    id: dialog
    title: I18n.t("about.title")
    bodyWidth: 412
    padding: Theme.xl
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside


    body: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("about.title")
        spacing: Theme.md
        RowLayout {
            spacing: Theme.md
            Image {
                source: "assets/branding/atlas-reader-icon.png"
                // Qt does not scale a PNG's sourceSize with the display, so ask for real pixels.
                sourceSize.width: 48 * Screen.devicePixelRatio
                sourceSize.height: 48 * Screen.devicePixelRatio
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                Accessible.ignored: true
            }
            ColumnLayout {
                spacing: 0
                Label {
                    text: I18n.t("app.name")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Label {
                    text: I18n.t("about.version", I18n.ltr(atlasVersion))
                    color: Theme.muted
                }
            }
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("about.body")
            color: Theme.ink
            wrapMode: Text.WordWrap
        }
        // Publisher (DerekSol) and its offer of custom software.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: dereksolColumn.implicitHeight + Theme.md * 2
            radius: Theme.radiusControl
            color: Theme.accentSoft
            ColumnLayout {
                id: dereksolColumn
                anchors.fill: parent
                anchors.margins: Theme.md
                spacing: Theme.xs
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: I18n.t("about.publisher")
                    color: Theme.ink
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: I18n.t("about.dereksolPitch")
                    color: Theme.ink
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    spacing: Theme.sm
                    AtlasButton {
                        kind: "primary"
                        iconName: "open"
                        text: I18n.t("about.visitDereksol")
                        onClicked: readerController.openExternalLink("https://dereksol.com")
                    }
                    AtlasButton {
                        iconName: "copy"
                        text: I18n.t("about.copyEmail")
                        onClicked: readerController.copyText("info@dereksol.com")
                    }
                }
                Label {
                    text: I18n.ltr("dereksol.com · info@dereksol.com")
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
            }
        }
        Label {
            Layout.fillWidth: true
            // One credit per line; every line starts at the interface's start edge.
            LayoutMirroring.enabled: false
            horizontalAlignment: I18n.rtl ? Text.AlignRight : Text.AlignLeft
            text: I18n.t("about.notices")
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
            wrapMode: Text.WordWrap
        }
        AtlasButton {
            Layout.alignment: Qt.AlignRight
            kind: "primary"
            text: I18n.t("action.close")
            onClicked: dialog.close()
        }
    }
}
