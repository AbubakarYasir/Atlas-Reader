import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Help → Check for Updates (ADR-0011). Shows what the update service is doing
// and offers to install a newer version in place.
Popup {
    id: dialog
    modal: true
    focus: true
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 3) : 0
    width: Math.min(460, (parent ? parent.width : 500) - 40)
    padding: Theme.xl
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    readonly property string phase: updates.state
    readonly property bool busy: phase === "checking" || phase === "downloading" || phase === "verifying"
        || phase === "installing"

    function checkNow() {
        updates.check(true)
        open()
    }
    function message() {
        switch (phase) {
        case "checking": return I18n.t("updates.checking")
        case "upToDate": return I18n.t("updates.upToDate", I18n.ltr(updates.currentVersion))
        case "available": return I18n.t("updates.available", I18n.ltr(updates.latestVersion), I18n.ltr(updates.currentVersion))
        case "failed": return I18n.t("updates.failed")
        case "downloading": return I18n.t("updates.downloading", Math.round(updates.progress * 100).toLocaleString(Qt.locale(I18n.language), "f", 0))
        case "verifying": return I18n.t("updates.verifying")
        case "downloadFailed": return I18n.t("updates.downloadFailed")
        case "installing": return I18n.t("updates.installing")
        }
        return ""
    }
    onClosed: if (phase === "upToDate" || phase === "failed" || phase === "downloadFailed") updates.cancel()

    background: Rectangle { color: Theme.raised; radius: Theme.radiusSurface; border.color: Theme.chromeLine }

    contentItem: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("updates.title")
        spacing: Theme.md
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("updates.title")
            color: Theme.ink
            font.pixelSize: Math.round(16 * I18n.sizeScale)
            font.weight: Font.DemiBold
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.md
            BusyIndicator {
                visible: dialog.phase === "checking" || dialog.phase === "verifying"
                running: visible
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
            }
            Label {
                id: statusLabel
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: dialog.message()
                color: dialog.phase === "failed" || dialog.phase === "downloadFailed" ? Theme.danger : Theme.ink
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                onTextChanged: if (dialog.opened && text.length > 0) Accessible.announce(text, Accessible.Polite)
            }
        }
        ProgressBar {
            visible: dialog.phase === "downloading"
            Layout.fillWidth: true
            from: 0
            to: 1
            value: updates.progress
            Accessible.name: statusLabel.text
        }
        Label {
            visible: dialog.phase === "available"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: updates.canInstall ? I18n.t("updates.installHint") : I18n.t("updates.portableHint")
            color: Theme.muted
            wrapMode: Text.WordWrap
        }
        // Buttons for the current state.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            AtlasButton {
                visible: dialog.phase === "available"
                text: I18n.t("updates.skip")
                onClicked: { updates.skipOffered(); dialog.close() }
            }
            AtlasButton {
                visible: dialog.phase === "available"
                iconName: "open"
                text: I18n.t("updates.notes")
                onClicked: updates.openReleasePage()
            }
            Item { Layout.fillWidth: true }
            AtlasButton {
                visible: dialog.phase === "failed"
                text: I18n.t("action.tryAgain")
                onClicked: updates.check(true)
            }
            AtlasButton {
                visible: dialog.phase === "available"
                text: I18n.t("updates.later")
                onClicked: dialog.close()
            }
            AtlasButton {
                id: installButton
                visible: dialog.phase === "available"
                kind: "primary"
                iconName: updates.canInstall ? "arrow_sync" : "open"
                text: updates.canInstall ? I18n.t("updates.install") : I18n.t("updates.downloadPage")
                onClicked: {
                    updates.downloadAndInstall()
                    if (!updates.canInstall) dialog.close()
                }
            }
            AtlasButton {
                visible: dialog.phase === "checking" || dialog.phase === "downloading"
                text: I18n.t("prefs.cancel")
                onClicked: { updates.cancel(); dialog.close() }
            }
            AtlasButton {
                visible: !dialog.busy && dialog.phase !== "available"
                kind: "primary"
                text: I18n.t("action.close")
                onClicked: dialog.close()
            }
        }
    }
}
