import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Export Bookmarks (N5.5): pick the format and which bookmarks, then the file.
// The Atlas bookmarks file is complete and can be imported again; Markdown and
// CSV are for reading and spreadsheets.
DialogWindow {
    id: dialog
    title: I18n.t("exchange.exportTitle")

    property string selectedTitle: ""   // the selected bookmark, for "this and below"
    property bool hasLocal: false       // any bookmarks made or changed in Atlas
    signal accepted(string format, string scope)

    function ask() {
        json.checked = true
        all.checked = true
        open()
    }

    bodyWidth: 432
    padding: Theme.xl
    closePolicy: Popup.CloseOnEscape

    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.xs
        horizontalAlignment: Text.AlignLeft
        color: Theme.muted
        font.family: I18n.uiFamily
        font.pixelSize: Theme.fontCaption
        font.weight: Font.DemiBold
    }

    body: ColumnLayout {
        spacing: Theme.sm
        Accessible.role: Accessible.Dialog
        Accessible.name: I18n.t("exchange.exportTitle")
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
                    text: I18n.t("exchange.exportTitle")
                    color: Theme.ink
                    font.family: I18n.uiFamily
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Heading { text: I18n.t("exchange.format") }
                ButtonGroup { id: formats }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    AtlasRadioButton { id: json; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatJson") }
                    AtlasRadioButton { id: markdown; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatMarkdown") }
                    AtlasRadioButton { id: csv; Layout.fillWidth: true; ButtonGroup.group: formats; text: I18n.t("exchange.formatCsv") }
                }
                Heading { text: I18n.t("exchange.scope") }
                ButtonGroup { id: scopes }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    AtlasRadioButton { id: all; Layout.fillWidth: true; ButtonGroup.group: scopes; text: I18n.t("exchange.scopeAll") }
                    AtlasRadioButton {
                        id: subtree
                        Layout.fillWidth: true
                        ButtonGroup.group: scopes
                        visible: dialog.selectedTitle.length > 0
                        text: I18n.t("exchange.scopeSubtree", dialog.selectedTitle)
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
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
            AtlasButton {
                id: defaultButton
                kind: "primary"
                iconName: "arrow_export"
                mirrorIcon: true
                text: I18n.t("exchange.exportAction")
                onClicked: {
                    dialog.close()
                    dialog.accepted(markdown.checked ? "markdown" : csv.checked ? "csv" : "json",
                                    subtree.checked ? "subtree" : local.checked ? "local" : "all")
                }
            }
        }
    }
}
