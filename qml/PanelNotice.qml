import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// A sentence in a side panel about the state of the book, with its buttons under it.
Rectangle {
    id: notice
    property string text: ""
    property bool warns: true
    property string iconName: warns ? "warning" : "info"
    property bool closable: false
    default property alias buttons: column.data
    signal closed()

    Layout.fillWidth: true
    Layout.leftMargin: Theme.sm
    Layout.rightMargin: Theme.sm
    Layout.bottomMargin: Theme.sm
    visible: text.length > 0
    implicitHeight: column.implicitHeight + Theme.sm * 2
    radius: Theme.radiusSmall
    color: warns ? Theme.warningSoft : Theme.rail
    border.width: Theme.highContrast ? 1 : 0
    border.color: Theme.line
    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: Theme.sm
        spacing: Theme.sm
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            IconImage {
                Layout.alignment: Qt.AlignTop
                source: Theme.icon(notice.iconName)
                sourceSize.width: 16; sourceSize.height: 16
                color: notice.warns ? Theme.warning : Theme.muted
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignLeft
                text: notice.text
                color: Theme.ink
                font.family: I18n.uiFamily
                font.pixelSize: Theme.fontCaption
            }
            AtlasToolButton {
                Layout.alignment: Qt.AlignTop
                visible: notice.closable
                iconSize: 12
                iconName: "dismiss"
                text: I18n.t("action.close")
                onClicked: notice.closed()
            }
        }
    }
}
