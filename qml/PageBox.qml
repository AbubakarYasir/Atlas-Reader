import QtQuick
import QtQuick.Controls.Basic

// "12 / 340" in one field, as in Foxit: type a page label or number and press Enter.
Rectangle {
    id: box
    required property var view
    required property bool labels   // the book names its pages itself
    signal refused(string typed)
    signal done()
    function edit() { field.forceActiveFocus() }

    implicitWidth: row.implicitWidth + 12
    radius: Theme.radiusSmall
    color: Theme.raised
    border.width: field.activeFocus ? Theme.fieldFocusLine : 1
    border.color: field.activeFocus ? Theme.focusRing : Theme.controlBorder
    HoverHandler { id: hover }
    MouseArea { // the number itself is narrow: a click beside it is meant for it too
        anchors.fill: parent
        cursorShape: Qt.IBeamCursor
        onPressed: if (!field.activeFocus) box.edit()
    }
    ToolTip.visible: hover.hovered && !field.activeFocus && box.view.pageCount > 0
    ToolTip.delay: Theme.tipDelay
    ToolTip.text: {
        const points = box.view.pageSizePoints(box.view.currentPage)
        const locale = I18n.locale
        const metric = Qt.locale().measurementSystem === Locale.MetricSystem
        const size = (value) => (value * (metric ? 25.4 : 1) / 72).toLocaleString(locale, "f", metric ? 0 : 1)
        return I18n.t(metric ? "nav.pageSize" : "nav.pageSizeInches", I18n.ltr(size(points.width) + " × " + size(points.height)))
    }
    Row {
        id: row
        anchors.centerIn: parent
        LayoutMirroring.enabled: false   // "12 / 340" reads left to right in every language
        LayoutMirroring.childrenInherit: true
        spacing: 4
        TextInput {
            id: field
            activeFocusOnTab: true
            width: Math.max(18, contentWidth)
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignRight
            color: Theme.ink
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
            font.pixelSize: Theme.fontCaption
            selectByMouse: true
            Accessible.role: Accessible.EditableText
            Accessible.name: I18n.t("nav.goToPage")
            Accessible.description: "Ctrl+G"
            Binding on text {
                when: !field.activeFocus
                restoreMode: Binding.RestoreNone // the number stays, chosen, when typing begins
                value: AppState.pageLabel(box.view, box.view.currentPage)
            }
            // Page labels first (Foxit: "iv", "A-3"), then plain page numbers.
            onAccepted: {
                const typed = text.trim()
                if (typed.length > 0 && !box.view.goToLabel(typed)) {
                    box.refused(typed)
                    selectAll()
                    return
                }
                box.view.forceActiveFocus()
            }
            onActiveFocusChanged: if (activeFocus) selectAll(); else box.done()
            Keys.onEscapePressed: box.view.forceActiveFocus()
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: box.labels ? "(" + box.view.currentPage + " / " + box.view.pageCount + ")" : "/ " + box.view.pageCount
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
        }
    }
}
