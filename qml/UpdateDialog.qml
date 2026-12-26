import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Help → Check for Updates (ADR-0011). Shows what the update service is doing
// and offers to install a newer version in place.
DialogWindow {
    id: dialog
    title: I18n.t("updates.title")
    bodyWidth: 412
    closePolicy: phase === "installing" ? Popup.NoAutoClose : Popup.CloseOnEscape

    readonly property string phase: updates.state
    readonly property bool fetching: phase === "downloading" || phase === "verifying"
    readonly property bool busy: fetching || phase === "checking" || phase === "installing"

    function checkNow() {
        updates.check(true)
        open()
    }
    // From the sign in the title bar: what is known already is shown at once.
    function openNow() {
        if (phase === "idle") checkNow()
        else open()
    }
    function message() {
        switch (phase) {
        case "checking": return I18n.t("updates.checking")
        case "upToDate": return I18n.t("updates.upToDate", I18n.ltr(updates.currentVersion))
        case "available": return I18n.t("updates.available", I18n.ltr(updates.latestVersion), I18n.ltr(updates.currentVersion))
        case "failed": return I18n.t("updates.failed")
        case "downloading": return I18n.t("updates.downloading", Math.round(updates.progress * 100).toLocaleString(I18n.locale, "f", 0))
        case "verifying": return I18n.t("updates.verifying")
        case "downloadFailed": return I18n.t("updates.downloadFailed")
        case "ready": return I18n.t(updates.installsOnClose ? "updates.readyOnClose" : "updates.ready", I18n.ltr(updates.latestVersion))
        case "installing": return I18n.t("updates.installing")
        }
        return ""
    }
    onOpened: if (phase === "ready") restartButton.forceActiveFocus()
    onClosed: if (phase === "upToDate" || phase === "failed" || phase === "downloadFailed" || phase === "checking") updates.cancel()
              else if (fetching) updates.goOnInBackground()


    body: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("updates.title")
        spacing: Theme.md
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.md
            AtlasSpinner {
                busy: dialog.phase === "checking" || dialog.phase === "verifying"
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
                // A download is spoken at every quarter, not at every percent.
                property int quarter: Math.floor(updates.progress * 4)
                function speak() { if (dialog.visible && text.length > 0) Accessible.announce(text, Accessible.Polite) }
                onTextChanged: if (dialog.phase !== "downloading") speak()
                onQuarterChanged: if (dialog.phase === "downloading") Qt.callLater(speak)
            }
        }
        AtlasProgressBar {
            visible: dialog.phase === "downloading"
            Layout.fillWidth: true
            value: updates.progress
            Accessible.name: statusLabel.text
        }
        Label {
            visible: dialog.phase === "available" || dialog.phase === "ready"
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
                id: restartButton
                visible: dialog.phase === "ready"
                kind: "primary"
                iconName: "arrow_sync"
                text: I18n.t("updates.restart")
                onClicked: updates.downloadAndInstall()
            }
            AtlasButton {
                visible: dialog.phase === "available" || dialog.phase === "ready"
                text: I18n.t("updates.later")
                onClicked: dialog.close()
            }
            AtlasButton {
                visible: dialog.fetching
                text: I18n.t("updates.background")
                onClicked: dialog.close()
            }
            AtlasButton {
                visible: dialog.phase === "checking" || dialog.phase === "downloading"
                text: I18n.t("prefs.cancel")
                onClicked: { updates.cancel(); dialog.close() }
            }
            AtlasButton {
                visible: !dialog.busy && dialog.phase !== "available" && dialog.phase !== "ready"
                kind: "primary"
                text: I18n.t("action.close")
                onClicked: dialog.close()
            }
        }
    }
}
