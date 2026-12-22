import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Help > About Atlas Reader: version, what Atlas is, and licence notices.
DialogWindow {
    id: dialog
    title: I18n.t("about.title")
    bodyWidth: 412
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    signal checkUpdatesRequested()

    body: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("about.title")
        spacing: Theme.md
        RowLayout {
            Layout.fillWidth: true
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
                Layout.fillWidth: true
                spacing: 0
                Label {
                    text: I18n.t("app.name")
                    color: Theme.ink
                    font.pixelSize: Theme.fontHeading
                }
                Label {
                    text: I18n.t("about.version", I18n.ltr(atlasVersion))
                    color: Theme.muted
                }
            }
            AtlasButton { text: I18n.t("updates.check"); onClicked: { dialog.close(); dialog.checkUpdatesRequested() } }
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("about.body")
            color: Theme.ink
            wrapMode: Text.WordWrap
        }
        // Publisher (DerekSol) and its offer of custom software.
        FieldGroup {
            title: I18n.t("about.publisherGroup")
            contentSpacing: Theme.sm
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("about.publisher") + " " + I18n.t("about.dereksolPitch")
                color: Theme.ink
                wrapMode: Text.WordWrap
            }
            Flow { // the address goes to a line of its own where the words are longer
                Layout.fillWidth: true
                spacing: Theme.sm
                AtlasButton { text: I18n.t("about.visitDereksol"); onClicked: readerController.openExternalLink("https://dereksol.com") }
                AtlasButton { text: I18n.t("about.copyEmail"); onClicked: readerController.copyText("info@dereksol.com") }
                Label { height: Theme.dialogControlHeight; verticalAlignment: Text.AlignVCenter; text: I18n.ltr("info@dereksol.com"); color: Theme.muted }
            }
        }
        Label {
            Layout.fillWidth: true
            // One credit per line; every line starts at the interface's start edge.
            LayoutMirroring.enabled: false
            horizontalAlignment: I18n.rtl ? Text.AlignRight : Text.AlignLeft
            text: I18n.t("about.notices")
            color: Theme.muted
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            AtlasButton { text: I18n.t("about.copyInfo"); onClicked: readerController.copyText(atlasSystem.details()) } // for a report
            AtlasButton { visible: atlasSystem.hasNotices(); text: I18n.t("about.licenses"); onClicked: atlasSystem.showNotices() }
            Item { Layout.fillWidth: true }
            AtlasButton {
                kind: "primary"
                text: I18n.t("action.close")
                onClicked: dialog.close()
            }
        }
    }
}
