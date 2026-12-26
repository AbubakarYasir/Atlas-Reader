import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Import Bookmarks (N5.5): what the file holds, a warning when it came from
// another book, and where the bookmarks go. Nothing changes until Import; the
// whole import is one Undo step.
DialogWindow {
    id: dialog
    title: I18n.t("exchange.importTitle")

    property var info: ({})             // BookmarkModel.readImport()
    property string selectedTitle: ""
    property bool hasBookmarks: false
    signal accepted(string mode)

    function ask(preview) {
        info = preview
        atEnd.checked = true
        open()
    }

    bodyWidth: 432
    closePolicy: Popup.CloseOnEscape

    body: ColumnLayout {
        spacing: Theme.sm
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("exchange.importTitle")
        // Enter presses the default button unless another button has focus.
        focus: true
        Keys.onReturnPressed: if (defaultButton.enabled) defaultButton.clicked()
        Keys.onEnterPressed: if (defaultButton.enabled) defaultButton.clicked()

        AtlasScrollView {
            id: bodyScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: body.implicitHeight
            ColumnLayout {
                id: body
                width: bodyScroll.availableWidth
                spacing: Theme.sm
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t("exchange.importSummary", dialog.info.count || 0)
                          + ((dialog.info.topTitles || []).length > 0 ? "\n" + I18n.t("exchange.startsWith", dialog.info.topTitles.join(I18n.t("exchange.listSeparator"))) : "")
                    color: Theme.ink
                    font.family: I18n.uiFamily
                }
                Label { // the file came from another book: pages may not match
                    Layout.fillWidth: true
                    visible: dialog.info.sameBook === false
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t("exchange.otherBook", dialog.info.fileName || "")
                    color: Theme.warning
                    font.family: I18n.uiFamily
                }
                ButtonGroup { id: modes }
                FieldGroup {
                    visible: dialog.hasBookmarks || dialog.selectedTitle.length > 0 // otherwise there is one place only
                    title: I18n.t("exchange.place")
                    AtlasRadioButton { id: atEnd; Layout.fillWidth: true; ButtonGroup.group: modes; text: I18n.t("exchange.modeEnd") }
                    AtlasRadioButton {
                        id: under
                        Layout.fillWidth: true
                        ButtonGroup.group: modes
                        visible: dialog.selectedTitle.length > 0
                        text: I18n.t("exchange.modeUnder", dialog.selectedTitle)
                    }
                    AtlasRadioButton { id: merge; Layout.fillWidth: true; ButtonGroup.group: modes; visible: dialog.hasBookmarks; text: I18n.t("exchange.modeMerge") }
                    AtlasRadioButton { id: replace; Layout.fillWidth: true; ButtonGroup.group: modes; visible: dialog.hasBookmarks; text: I18n.t("exchange.modeReplace") }
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t("exchange.importSafety")
                    color: Theme.muted
                    font.family: I18n.uiFamily
                }
            }
        }
        RowLayout {
            id: footer
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton {
                id: defaultButton
                kind: "primary"
                text: I18n.t("exchange.importAction")
                onClicked: {
                    dialog.close()
                    dialog.accepted(under.checked ? "under" : merge.checked ? "merge" : replace.checked ? "replace" : "end")
                }
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
