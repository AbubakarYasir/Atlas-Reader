import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Moves and replacements found by a scan that could change which book is which (N3).
DialogWindow {
    id: dialog
    title: I18n.t("review.title")
    bodyWidth: 620

    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            text: I18n.t("review.explanation")
            color: Theme.ink
            wrapMode: Text.WordWrap
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(360, dialog.maximumContentHeight - 120)
            color: Theme.raised
            border.width: 1
            border.color: Theme.line
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                model: libraryController.pendingProposals
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: AtlasScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: dialog.title
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: facts.implicitHeight + Theme.md
                    Accessible.role: Accessible.ListItem
                    Accessible.name: kind.text + ". " + from.text + ". " + to.text
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: Theme.line }
                    RowLayout {
                        id: facts
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.sm; rightMargin: Theme.lg }
                        spacing: Theme.md
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                id: kind
                                text: I18n.t(row.modelData.canApply ? "review.verified" : "review.ambiguous")
                                color: row.modelData.canApply ? Theme.ink : Theme.warning
                            }
                            Label { id: from; Layout.fillWidth: true; horizontalAlignment: Text.AlignLeft; text: I18n.t("review.from", I18n.isolate(row.modelData.beforePath)); color: Theme.muted; elide: Text.ElideMiddle }
                            Label { id: to; Layout.fillWidth: true; horizontalAlignment: Text.AlignLeft; text: I18n.t("review.to", I18n.isolate(row.modelData.candidatePath)); color: Theme.muted; elide: Text.ElideMiddle }
                        }
                        AtlasButton { visible: row.modelData.canApply; text: I18n.t("review.apply"); onClicked: libraryController.applyProposal(row.modelData.id) }
                        AtlasButton { text: I18n.t("review.dismiss"); onClicked: libraryController.dismissProposal(row.modelData.id) }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: libraryController.pendingCount === 0
                    text: I18n.t("review.none")
                    color: Theme.muted
                }
            }
        }
        AtlasButton { Layout.alignment: Qt.AlignRight; kind: "primary"; text: I18n.t("action.close"); onClicked: dialog.close() }
    }
}
