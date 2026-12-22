import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Save into the PDF (N5.4, ADR-0009): shown before the first save of a book in
// this session. Says what will happen in plain words and offers the one real
// choice (also remove the PDF bookmarks deleted in Atlas). Later saves of the
// same book go straight ahead with the same choice. A flattened copy always asks.
DialogWindow {
    id: dialog
    title: I18n.t(mode === "flatten" ? "save.flatTitle" : mode === "copy" ? "save.copyTitle" : "save.title")

    required property var bookmarks     // BookmarkModel
    required property var comments      // AnnotationDocument
    property string mode: "save"        // "save", "copy" or "flatten"
    signal accepted(bool removeHidden, string mode)

    property var preview: ({})
    property var counts: ({ added: 0, changed: 0, removed: 0 })
    readonly property bool commentWork: counts.added + counts.changed + counts.removed > 0
    readonly property bool bookmarkWork: (current.added || 0) + (current.changed || 0) > 0 || bookmarks.hiddenCount > 0
    function ask(forMode) {
        mode = forMode
        counts = comments.saveCounts()
        removeHidden.checked = false
        preview = bookmarks.savePreview(false)
        open()
    }
    readonly property bool nothingToWrite: mode === "save" && !commentWork && current.refusal === "nothingToSave"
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
                    visible: dialog.mode !== "flatten" && (dialog.bookmarkWork || !dialog.commentWork)
                    text: I18n.t("save.summary", dialog.current.added || 0, dialog.current.changed || 0, dialog.current.kept || 0)
                    color: Theme.ink
                    font.family: I18n.uiFamily
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    visible: dialog.mode === "flatten" || dialog.commentWork
                    text: dialog.mode === "flatten" ? I18n.t("save.flatExplain")
                          : I18n.t("save.comments", dialog.counts.added, dialog.counts.changed, dialog.counts.removed)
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
                    text: I18n.t(dialog.mode === "save" ? "save.safety" : "save.copySafety")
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
                text: I18n.t(dialog.mode === "save" ? "save.action" : "save.copyNext")
                enabled: !dialog.current.refusal || (dialog.current.refusal === "nothingToSave" && (dialog.mode !== "save" || dialog.commentWork || dialog.bookmarks.hiddenCount > 0))
                onClicked: { dialog.close(); dialog.accepted(removeHidden.checked, dialog.mode) }
            }
        }
    }
}
