import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs

// Ten colours in two rows and a button for any other colour (FOXIT_PARITY §3.8.1).
// The current colour has a grey square behind it.
Row {
    id: swatches

    property color current: "transparent"
    property bool allowNone: false      // also offers no colour at all: "transparent"
    property int swatchFocus: Qt.StrongFocus
    signal picked(color value)

    spacing: Theme.xs
    readonly property int side: Theme.touch ? 36 : 26

    Grid {
        rows: 2
        flow: Grid.LeftToRight
        columns: 5
        Repeater {
            model: CommentTools.colors
            delegate: AbstractButton {
                id: swatch
                required property var modelData
                implicitWidth: swatches.side
                implicitHeight: swatches.side
                hoverEnabled: true
                focusPolicy: swatches.swatchFocus
                text: I18n.t(modelData.key)
                readonly property bool on: Qt.colorEqual(modelData.value, swatches.current)
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                Accessible.checked: on
                ToolTip.visible: hovered || visualFocus
                ToolTip.delay: Theme.tipDelay
                ToolTip.text: text
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: swatches.picked(modelData.value)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: swatch.on ? Theme.controlBorder : swatch.hovered ? Theme.hover : "transparent"
                    border.width: Theme.markWidth(swatch.visualFocus, swatch.on, swatch.hovered)
                    border.color: Theme.markColor(swatch.visualFocus)
                }
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        radius: Theme.radiusSmall
                        color: swatch.modelData.value
                        border.width: 1
                        border.color: Qt.alpha(Theme.ink, 0.35)
                    }
                }
            }
        }
    }
    AbstractButton {
        id: none
        anchors.verticalCenter: parent.verticalCenter
        visible: swatches.allowNone
        implicitWidth: swatches.side
        implicitHeight: swatches.side
        hoverEnabled: true
        focusPolicy: swatches.swatchFocus
        text: I18n.t("comment.noFill")
        readonly property bool on: swatches.current.a === 0
        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.checked: on
        ToolTip.visible: hovered || visualFocus
        ToolTip.delay: Theme.tipDelay
        ToolTip.text: text
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        onClicked: swatches.picked("transparent")
        background: Rectangle {
            radius: Theme.radiusSmall
            color: none.on ? Theme.controlBorder : none.hovered ? Theme.hover : "transparent"
            border.width: Theme.markWidth(none.visualFocus, none.on, none.hovered)
            border.color: Theme.markColor(none.visualFocus)
        }
        contentItem: Item {
            Rectangle {   // white with a red stroke across: no colour, as in other programs
                anchors.centerIn: parent
                width: 16
                height: 16
                radius: Theme.radiusSmall
                color: "#ffffff"
                border.width: 1
                border.color: Qt.alpha(Theme.ink, 0.35)
                clip: true
                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: 2
                    rotation: -45
                    antialiasing: true
                    color: "#d13438"
                }
            }
        }
    }
    AtlasIconButton {
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: swatches.side
        implicitHeight: swatches.side
        iconSize: 16
        cornerRadius: 2
        focusPolicy: swatches.swatchFocus
        iconName: "color"
        text: I18n.t("comment.moreColors")
        onClicked: { dialog.selectedColor = swatches.current.a === 0 ? "#ffffff" : swatches.current; dialog.open() }
    }
    ColorDialog {
        id: dialog
        title: I18n.t("comment.moreColors")
        onAccepted: swatches.picked(selectedColor)
    }
}
