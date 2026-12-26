import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Export Bookmarks (N5.5): pick the format and which bookmarks, then the file.
// The Atlas bookmarks file is complete and can be imported again; the XML is the one that
// Foxit reads and writes; Markdown and CSV are for reading and spreadsheets.
DialogWindow {
    id: dialog
    title: I18n.t("exchange.exportTitle")

    property string selectedTitle: ""   // the selected bookmark, for "this and below"
    property int selectedCount: 0       // how many are selected
    property bool hasLocal: false       // any bookmarks made or changed in Atlas
    signal accepted(string format, string scope)

    function ask(chosen) {
        json.checked = true
        if (chosen) subtree.checked = true
        else all.checked = true
        open()
    }

    bodyWidth: 432
    closePolicy: Popup.CloseOnEscape

    body: ColumnLayout {
        spacing: Theme.sm
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("exchange.exportTitle")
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
                ButtonGroup { id: formats }
                FieldGroup {
                    title: I18n.t("exchange.format")
                    AtlasRadioButton { id: json; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatJson") }
                    AtlasRadioButton { id: foxit; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatFoxit") }
                    AtlasRadioButton { id: markdown; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatMarkdown") }
                    AtlasRadioButton { id: csv; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatCsv") }
                }
                ButtonGroup { id: scopes }
                FieldGroup {
                    title: I18n.t("exchange.scope")
                    AtlasRadioButton { id: all; Layout.fillWidth: true; ButtonGroup.group: scopes; text: I18n.t("exchange.scopeAll") }
                    AtlasRadioButton {
                        id: subtree
                        Layout.fillWidth: true
                        ButtonGroup.group: scopes
                        visible: dialog.selectedTitle.length > 0
                        text: dialog.selectedCount > 1 ? I18n.t("exchange.scopeChosen", dialog.selectedCount) : I18n.t("exchange.scopeSubtree", dialog.selectedTitle)
                    }
                    AtlasRadioButton {
                        id: local
                        Layout.fillWidth: true
                        ButtonGroup.group: scopes
                        enabled: dialog.hasLocal
                        text: I18n.t("exchange.scopeLocal")
                    }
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
                text: I18n.t("exchange.exportAction")
                onClicked: {
                    dialog.close()
                    dialog.accepted(markdown.checked ? "markdown" : csv.checked ? "csv" : foxit.checked ? "foxit" : "json",
                                    subtree.checked ? "subtree" : local.checked ? "local" : "all")
                }
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
