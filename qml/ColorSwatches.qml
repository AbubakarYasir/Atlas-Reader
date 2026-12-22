import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs

// Ten colours in two rows and a button for any other colour (FOXIT_PARITY §3.8.1).
// The current colour has a grey square behind it.
Row {
    id: swatches

    property color current: "transparent"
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
                checked: Qt.colorEqual(modelData.value, swatches.current)
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                Accessible.checked: checked
                ToolTip.visible: hovered || visualFocus
                ToolTip.delay: 500
                ToolTip.text: text
                onClicked: swatches.picked(modelData.value)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: swatch.checked ? Theme.controlBorder : swatch.hovered ? Theme.hover : "transparent"
                    border.width: swatch.visualFocus ? 2 : 0
                    border.color: Theme.focusRing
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
    AtlasIconButton {
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: swatches.side
        implicitHeight: swatches.side
        iconSize: 16
        cornerRadius: 2
        focusPolicy: swatches.swatchFocus
        iconName: "color"
        text: I18n.t("comment.moreColors")
        onClicked: { dialog.selectedColor = swatches.current; dialog.open() }
    }
    ColorDialog {
        id: dialog
        title: I18n.t("comment.moreColors")
        onAccepted: swatches.picked(selectedColor)
    }
}
