import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Search panel (Foxit Advanced Search, Ctrl+Shift+F; N4.5): docked on the
// trailing side. Results stream in page by page with their surrounding text;
// Arabic and Urdu matching ignores harakat, tatweel and letter variants.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    property bool canMark: false       // the results can be highlighted
    signal markRequested()
    signal closeRequested()

    function focusField(text) {
        if (text && text.length > 0) field.text = text
        field.forceActiveFocus()
        field.selectAll()
    }
    function run() {
        view.find(field.text, preferences.searchMatchCase, preferences.searchWholeWords)
    }

    color: Theme.panel
    Keys.onEscapePressed: closeRequested() // the field clears its text first
    Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: Theme.chromeLine }

    Connections {
        target: preferences
        function onSearchOptionsChanged() { if (panel.visible && field.text.trim().length > 0) panel.run() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.xs
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("panel.search")
                color: Theme.ink
                font.pixelSize: Theme.fontBody
            }
            AtlasToolButton {
                iconName: "dismiss"
                text: I18n.t("action.close")
                onClicked: panel.closeRequested()
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        AtlasSearchField {
            id: field
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            placeholderText: I18n.t("find.placeholder")
            selectByMouse: true
            font.family: I18n.contentFamily(text) || I18n.uiFamily
            Accessible.name: I18n.t("panel.search")
            onAccepted: panel.run()
            onCleared: panel.view.clearSearch()
        }
        ColumnLayout {
            Layout.leftMargin: Theme.sm
            Layout.rightMargin: Theme.sm
            spacing: 0
            AtlasCheckBox {
                text: I18n.t("find.wholeWords")
                checked: preferences.searchWholeWords
                onToggled: preferences.searchWholeWords = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
            AtlasCheckBox {
                text: I18n.t("find.matchCase")
                checked: preferences.searchMatchCase
                onToggled: preferences.searchMatchCase = checked
                font.pixelSize: Theme.fontCaption
                padding: 2
            }
        }
        AtlasButton {
            Layout.alignment: Qt.AlignRight
            Layout.margins: Theme.sm
            kind: "primary"
            iconName: "search"
            text: I18n.t("find.search")
            enabled: field.text.trim().length > 0
            onClicked: panel.run()
        }

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: !panel.view.hasText && panel.view.textReady
            text: I18n.t("find.noText")
            color: Theme.warning
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            Layout.bottomMargin: Theme.xs
            visible: panel.view.searchQuery.length > 0
            onTextChanged: (text) => { if (visible && !panel.view.searching) Accessible.announce(text, Accessible.Polite) }
            text: panel.view.searching
                ? I18n.t("find.progress", panel.view.searchHits.length, Math.round(panel.view.searchProgress * 100))
                : panel.view.searchHits.length === 0 ? I18n.t("find.noResults")
                : I18n.t("find.total", panel.view.searchHits.length)
            color: Theme.muted
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
        }
        ProgressBar {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            visible: panel.view.searching
            value: panel.view.searchProgress
            Accessible.name: I18n.t("find.searching")
        }
        AtlasButton {
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.md
            Layout.bottomMargin: Theme.sm
            visible: panel.canMark && !panel.view.searching && panel.view.searchHits.length > 0
            iconName: "highlight"
            text: I18n.t("comments.highlightResults")
            onClicked: panel.markRequested()
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            model: panel.view.searchHits
            currentIndex: panel.view.searchIndex
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            ScrollBar.vertical: AtlasScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: I18n.t("find.results")
            Keys.onReturnPressed: panel.view.showSearchHit(currentIndex)
            Keys.onEnterPressed: panel.view.showSearchHit(currentIndex)

            delegate: AbstractButton {
                id: hitRow
                required property int index
                required property var modelData
                width: ListView.view.width
                implicitHeight: hitText.implicitHeight + 10
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.before + modelData.match + modelData.after
                Accessible.selected: index === panel.view.searchIndex
                onClicked: panel.view.showSearchHit(index)
                background: Rectangle {
                    color: hitRow.index === panel.view.searchIndex ? Theme.selectedRow : hitRow.down ? Theme.pressed : hitRow.hovered ? Theme.hover : "transparent"
                    // Where the arrow keys are; Enter goes there.
                    readonly property bool ringed: list.activeFocus && hitRow.ListView.isCurrentItem && atlasAccessibility.keyboardInUse
                    border.width: Theme.markWidth(ringed, hitRow.index === panel.view.searchIndex, hitRow.hovered)
                    border.color: Theme.markColor(ringed)
                }
                Text {
                    id: pageNumber
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.scrollBar + 2
                    anchors.top: parent.top
                    anchors.topMargin: 5
                    text: I18n.t("find.pageShort", I18n.isolate(AppState.pageLabel(panel.view, hitRow.modelData.page + 1)))
                    color: Theme.muted
                    font.pixelSize: Theme.fontCaption
                }
                contentItem: Text {
                    id: hitText
                    // Bold splits a word into separately shaped runs; a zero-width
                    // joiner on both sides keeps Arabic and Urdu letters connected.
                    readonly property string joinBefore: hitRow.modelData.joinsBefore ? "\u200D" : ""
                    readonly property string joinAfter: hitRow.modelData.joinsAfter ? "\u200D" : ""
                    // the page number sits on the trailing side in either direction
                    leftPadding: hitRow.mirrored ? pageNumber.implicitWidth + Theme.scrollBar + Theme.sm : Theme.md
                    rightPadding: hitRow.mirrored ? Theme.md : pageNumber.implicitWidth + Theme.scrollBar + Theme.sm
                    topPadding: 5
                    bottomPadding: 5
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: Theme.ink
                    font.family: I18n.contentFamily(hitRow.modelData.match)
                    font.pixelSize: Theme.fontCaption
                    text: panel.escapeHtml(hitRow.modelData.before) + joinBefore + "<b>" + joinBefore
                        + panel.escapeHtml(hitRow.modelData.match) + joinAfter + "</b>" + joinAfter
                        + panel.escapeHtml(hitRow.modelData.after)
                }
            }
        }
    }

    function escapeHtml(s) {
        return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
}
