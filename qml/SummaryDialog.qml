import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Summarize Comments: which comments go into a PDF to read or print, or into a table for a
// spreadsheet, and how the PDF looks. The same choices as Foxit's PDF Summary and CSV Summary.
DialogWindow {
    id: dialog
    title: I18n.t("comments.summarize").replace("…", "")
    required property var annotations   // AnnotationDocument
    required property var comments      // CommentsModel
    required property var view
    property string scope: "all"
    property string kind: ""            // "": every type
    property string type: "pdf"
    property string paper: "A4"
    property string size: "medium"
    // choices: { kinds, pages, paper, size, open }, pages as first and last by turns
    signal accepted(string type, string scope, var choices)

    readonly property bool partly: comments.shown < comments.total
    readonly property int selectedCount: annotations.selection.length
    readonly property var pages: allPages.checked ? [] : visiblePages.checked ? view.visiblePages() : view.pagesIn(pagesField.text)
    readonly property bool pagesWrong: rangePages.checked && pages.length === 0

    function ask() {
        const last = preferences.commentSummary
        type = last.type
        paper = last.paper
        size = last.size
        openAfter.checked = last.open
        kind = ""
        scope = selectedCount > 1 ? "selected" : partly ? "shown" : "all"
        allPages.checked = true
        pagesField.text = "1-" + view.pageCount
        open()
    }
    function create() {
        preferences.commentSummary = { type: type, paper: paper, size: size, open: openAfter.checked }
        close()
        accepted(type, scope, { kinds: kind.length > 0 ? [kind] : [], pages: pages, paper: paper, size: size, open: openAfter.checked })
    }

    bodyWidth: 520

    component Name: Label {
        horizontalAlignment: Text.AlignLeft
        color: enabled ? Theme.ink : Theme.muted
    }
    component Choice: AtlasComboBox {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    body: ColumnLayout {
        spacing: Theme.sm
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        // Enter presses the default button unless another button has focus.
        focus: true
        Keys.onReturnPressed: if (defaultButton.enabled) defaultButton.clicked()
        Keys.onEnterPressed: if (defaultButton.enabled) defaultButton.clicked()

        AtlasScrollView {
            id: bodyScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: content.implicitHeight
            ColumnLayout {
                id: content
                width: bodyScroll.availableWidth
                spacing: Theme.sm

                ButtonGroup { id: types }
                FieldGroup {
                    title: I18n.t("exchange.format")
                    AtlasRadioButton { Layout.fillWidth: true; ButtonGroup.group: types; checked: dialog.type === "pdf"; text: I18n.t("comments.summaryPdf"); onClicked: dialog.type = "pdf" }
                    AtlasRadioButton { Layout.fillWidth: true; ButtonGroup.group: types; checked: dialog.type === "csv"; text: I18n.t("comments.summaryCsv"); onClicked: dialog.type = "csv" }
                    GridLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.xs
                        enabled: dialog.type === "pdf"
                        columns: 4
                        columnSpacing: Theme.sm
                        Name { text: I18n.t("comments.paperSize") }
                        Choice {
                            name: I18n.t("comments.paperSize")
                            model: ["A3", "A4", "A5", "Letter", "Legal"].map(paper => ({ value: paper, label: paper }))
                            value: dialog.paper
                            onChosen: (paper) => dialog.paper = paper
                        }
                        Name { Layout.leftMargin: Theme.sm; text: I18n.t("comments.fontSize") }
                        Choice {
                            name: I18n.t("comments.fontSize")
                            model: ["small", "medium", "large"].map(size => ({ value: size, label: I18n.t("comments.size." + size) }))
                            value: dialog.size
                            onChosen: (size) => dialog.size = size
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    ButtonGroup { id: scopes }
                    FieldGroup {
                        Layout.preferredWidth: 1
                        Layout.fillHeight: true
                        title: I18n.t("panel.comments")
                        AtlasRadioButton { Layout.fillWidth: true; ButtonGroup.group: scopes; checked: dialog.scope === "all"; text: I18n.t("comments.scopeAll"); onClicked: dialog.scope = "all" }
                        AtlasRadioButton {
                            Layout.fillWidth: true
                            ButtonGroup.group: scopes
                            enabled: dialog.partly && dialog.comments.shown > 0
                            checked: dialog.scope === "shown"
                            text: I18n.t("comments.scopeShown")
                            onClicked: dialog.scope = "shown"
                        }
                        AtlasRadioButton {
                            Layout.fillWidth: true
                            ButtonGroup.group: scopes
                            enabled: dialog.selectedCount > 0
                            checked: dialog.scope === "selected"
                            text: I18n.t("comments.scopeSelected")
                            onClicked: dialog.scope = "selected"
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.xs
                            spacing: Theme.sm
                            Name { text: I18n.t("comments.filterType") }
                            Choice {
                                name: I18n.t("comments.filterType")
                                model: [{ value: "", label: I18n.t("comments.anyType") }].concat(dialog.comments.allKinds.map(kind => ({ value: kind, label: I18n.t(CommentTools.kind(kind).key) })))
                                value: dialog.kind
                                onChosen: (kind) => dialog.kind = kind
                            }
                        }
                    }
                    ButtonGroup { id: pageChoice }
                    FieldGroup {
                        Layout.preferredWidth: 1
                        Layout.fillHeight: true
                        title: I18n.t("autoBookmarks.pages")
                        AtlasRadioButton { id: allPages; Layout.fillWidth: true; checked: true; ButtonGroup.group: pageChoice; text: I18n.t("autoBookmarks.allPages") }
                        AtlasRadioButton { id: visiblePages; Layout.fillWidth: true; ButtonGroup.group: pageChoice; text: I18n.t("comments.visiblePages") }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            AtlasRadioButton { id: rangePages; ButtonGroup.group: pageChoice; text: I18n.t("autoBookmarks.pagesFromTo"); onClicked: { pagesField.forceActiveFocus(); pagesField.selectAll() } }
                            AtlasTextField {
                                id: pagesField
                                Layout.fillWidth: true
                                enabled: rangePages.checked
                                wrong: dialog.pagesWrong
                                Accessible.name: I18n.t("autoBookmarks.pages")
                                Accessible.description: I18n.t(dialog.pagesWrong ? "autoBookmarks.pagesWrong" : "autoBookmarks.pagesHint")
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.leftMargin: 24 // the right side in Arabic and Urdu
                            horizontalAlignment: Text.AlignLeft
                            wrapMode: Text.WordWrap
                            text: I18n.t(dialog.pagesWrong ? "autoBookmarks.pagesWrong" : "autoBookmarks.pagesHint")
                            color: dialog.pagesWrong ? Theme.danger : Theme.muted
                        }
                    }
                }
                AtlasCheckBox { id: openAfter; Layout.fillWidth: true; text: I18n.t("comments.openAfter") }
            }
        }
        RowLayout {
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton {
                id: defaultButton
                kind: "primary"
                enabled: !dialog.pagesWrong
                text: I18n.t("comments.create")
                onClicked: dialog.create()
            }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
