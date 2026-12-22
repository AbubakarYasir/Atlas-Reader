import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Asks for one name, beside a small picture of what it is for.
DialogWindow {
    id: dialog
    default property alias picture: beside.data
    property alias placeholder: field.placeholderText
    signal named(string name)

    function askName(now) {
        field.text = now
        open()
        field.selectAll()
        field.forceActiveFocus(Qt.TabFocusReason)
    }
    function apply() { named(field.text.trim()); close() }

    bodyWidth: 340
    body: ColumnLayout {
        spacing: Theme.md
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            Item { id: beside; implicitWidth: childrenRect.width; implicitHeight: childrenRect.height }
            AtlasTextField {
                id: field
                Layout.fillWidth: true
                maximumLength: 40
                Accessible.name: dialog.title
                font.family: I18n.contentFamily(text) || I18n.uiFamily
                onAccepted: dialog.apply()
            }
        }
        RowLayout {
            Layout.topMargin: Theme.sm
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
            AtlasButton { kind: "primary"; text: I18n.t("prefs.ok"); onClicked: dialog.apply() }
            AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
        }
    }
}
