import QtQuick
import QtQuick.Controls.impl

// How a row of a menu looks (AtlasMenuItem): its fill, icon or check mark, words, keys
// and the arrow of a submenu.
Item {
    id: face
    required property var row
    readonly property bool turned: row.mirrored
    readonly property bool marked: row.choice && row.on

    implicitWidth: row.checkColumn + labelText.implicitWidth + row.arrowColumn
        + (keysText.text.length > 0 ? Theme.xxl + keysText.implicitWidth : 0)
    implicitHeight: Math.max(labelText.implicitHeight, keysText.implicitHeight)

    Rectangle {
        x: -face.row.leftPadding
        y: -face.row.topPadding
        width: face.row.width
        height: face.row.height
        radius: Theme.radiusSmall
        color: face.row.highlighted && face.row.enabled ? Theme.hover : "transparent"
        border.width: Theme.highContrast && face.row.highlighted ? 1 : 0
        border.color: Theme.ink
    }
    // The icon, or the check mark on a tinted square when the row is on.
    Rectangle {
        width: 20
        height: 20
        x: face.turned ? face.width + face.row.rightPadding - width - Theme.xs : Theme.xs - face.row.leftPadding
        anchors.verticalCenter: parent.verticalCenter
        visible: face.marked || face.row.iconName.length > 0
        opacity: face.row.enabled ? 1 : Theme.greyed
        radius: Theme.radiusSmall
        color: face.marked && !Theme.highContrast ? (Theme.dark ? Theme.menuLine : Theme.pressed) : "transparent"
        IconImage {
            anchors.centerIn: parent
            source: face.marked ? Theme.icon("checkmark") : face.row.iconName.length > 0 ? Theme.icon(face.row.iconName) : ""
            mirror: face.turned && !face.marked && Theme.turnsRound(face.row.iconName)
            sourceSize.width: 16
            sourceSize.height: 16
            color: Theme.ink
        }
    }
    Text {
        id: labelText
        readonly property real room: face.width - face.row.checkColumn - face.row.arrowColumn
            - (keysText.text.length > 0 ? Theme.sm + keysText.implicitWidth : 0)
        width: Math.min(implicitWidth, room)
        x: face.turned ? face.width - face.row.checkColumn - width : face.row.checkColumn
        anchors.verticalCenter: parent.verticalCenter
        opacity: face.row.enabled ? 1 : Theme.greyed
        text: face.row.label
        font: face.row.font
        color: Theme.ink
        elide: Text.ElideRight
    }
    Text {
        id: keysText
        x: face.turned ? 0 : face.width - width
        anchors.verticalCenter: parent.verticalCenter
        opacity: face.row.enabled ? 1 : Theme.greyed
        text: face.row.shortcut
        font: face.row.font
        color: Theme.muted
    }
    IconImage {
        x: face.turned ? 0 : face.width - width
        anchors.verticalCenter: parent.verticalCenter
        visible: face.row.subMenu !== null
        source: visible ? Theme.icon(face.turned ? "chevron_left" : "chevron_right") : ""
        sourceSize.width: 12
        sourceSize.height: 12
        color: Theme.ink
    }
}
