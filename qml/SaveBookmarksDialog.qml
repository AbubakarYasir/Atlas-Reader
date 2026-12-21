import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Save into the PDF (N5.4, ADR-0009): shown before the first save of a book in
// this session. Says what will happen in plain words and offers the one real
// choice (also remove the PDF bookmarks deleted in Atlas). Later saves of the
// same book go straight ahead with the same choice.
DialogWindow {
    id: dialog
    title: I18n.t(copy ? "save.copyTitle" : "save.title")

    required property var bookmarks     // BookmarkModel
    property bool copy: false           // asked before Save a Copy instead
    signal accepted(bool removeHidden, bool copy)

    property var preview: ({})
    function ask(forCopy) {
        copy = forCopy
        removeHidden.checked = false
        preview = bookmarks.savePreview(false)
        open()
    }
    readonly property var current: removeHidden.checked ? bookmarks.savePreview(true) : preview

    bodyWidth: 412
    padding: Theme.xl
    closePolicy: Popup.CloseOnEscape

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        // Enter presses the default button unless another button has focus.
        focus: true
        Keys.onReturnPressed: if (defaultButton.enabled) defaultButton.clicked()
        Keys.onEnterPressed: if (defaultButton.enabled) defaultButton.clicked()

        ScrollView {
            id: bodyScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: body.implicitHeight
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: body
                width: bodyScroll.availableWidth
                spacing: Theme.sm
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: dialog.title
                    color: Theme.ink
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t("save.summary", dialog.current.added || 0, dialog.current.changed || 0, dialog.current.kept || 0)
                    color: Theme.ink
                    font.family: I18n.uiFamily
                }
                AtlasCheckBox {
                    id: removeHidden
                    Layout.fillWidth: true
                    visible: dialog.bookmarks.hiddenCount > 0
                    text: I18n.t("save.removeHidden", dialog.bookmarks.hiddenCount)
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t(dialog.copy ? "save.copySafety" : "save.safety")
                    color: Theme.muted
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontCaption
                }
            }
        }
        RowLayout {
            id: footer
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
            AtlasButton {
                id: defaultButton
                kind: "primary"
                iconName: "save"
                text: I18n.t(dialog.copy ? "save.copyNext" : "save.action")
                enabled: !dialog.current.refusal || (dialog.copy && dialog.current.refusal === "nothingToSave")
                onClicked: { dialog.close(); dialog.accepted(removeHidden.checked, dialog.copy) }
            }
        }
    }
}
