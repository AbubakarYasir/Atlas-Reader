import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A group heading inside a settings page: bold text and a hairline to the
// end of the row. Groups are separated by space, not by boxes (DESIGN.md §6).
RowLayout {
    id: heading
    property alias text: label.text
    Layout.fillWidth: true
    Layout.bottomMargin: 2
    spacing: Theme.sm
    Accessible.role: Accessible.Heading
    Accessible.name: label.text
    Label {
        id: label
        color: Theme.inkStrong
        font.family: I18n.uiFamily
        font.pixelSize: Math.round(13 * I18n.sizeScale)
        font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignLeft
        Accessible.ignored: true
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        implicitHeight: 1
        color: Theme.line
    }
}
