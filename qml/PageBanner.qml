import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// A sentence across the top of the page, with its buttons at the end and a close button.
Rectangle {
    id: banner
    property string text: ""
    property string iconName: "warning"
    property bool closable: true
    default property alias buttons: extra.data
    signal closed()

    height: visible ? row.implicitHeight + Theme.xs * 2 : 0
    color: Theme.warningSoft
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
    RowLayout {
        id: row
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.xs
        spacing: Theme.sm
        IconImage {
            source: Theme.icon(banner.iconName)
            sourceSize.width: 16; sourceSize.height: 16
            color: Theme.ink
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            text: banner.text
            color: Theme.ink
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontCaption
        }
        RowLayout { id: extra; spacing: Theme.sm }
        AtlasIconButton {
            implicitWidth: Theme.touch ? 40 : 24
            implicitHeight: implicitWidth
            iconSize: 12
            cornerRadius: Theme.radiusSmall
            visible: banner.closable
            iconName: "dismiss"
            text: I18n.t("action.close")
            onClicked: banner.closed()
        }
    }
}
