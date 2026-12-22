import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// What one colour of comments means to the reader. Empty: its usual name again.
DialogWindow {
    id: dialog
    title: I18n.t("comment.nameColorTitle")
    property color swatch
    readonly property string code: String(Qt.rgba(swatch.r, swatch.g, swatch.b, 1)).toLowerCase()

    function ask(value) {
        swatch = value
        field.text = preferences.colorNames[code] || ""
        open()
        field.selectAll()
        field.forceActiveFocus(Qt.TabFocusReason)
    }
    function apply() {
        preferences.colorNames = Object.assign({}, preferences.colorNames, { [code]: field.text })
        close()
    }

    bodyWidth: 340
    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            Rectangle {
                implicitWidth: 20; implicitHeight: 20; radius: Theme.radiusSmall
                color: dialog.swatch
                border.width: 1
                border.color: Theme.controlBorder
            }
            AtlasTextField {
                id: field
                Layout.fillWidth: true
                maximumLength: 40
                placeholderText: CommentTools.usualColorName(dialog.swatch)
                Accessible.name: dialog.title
                font.family: I18n.contentFamily(text) || I18n.uiFamily
                onAccepted: dialog.apply()
            }
        }
        RowLayout {
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { kind: "primary"; Layout.minimumWidth: 88; text: I18n.t("prefs.ok"); onClicked: dialog.apply() }
            AtlasButton { Layout.minimumWidth: 88; text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
