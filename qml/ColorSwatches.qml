import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Dialogs

// Ten colours in two rows, the reader's own last ones below, and buttons for any other
// colour and for one taken from the page (FOXIT_PARITY §3.8.1).
// The current colour has a grey square behind it.
Row {
    id: swatches

    required property string name        // which colour it sets, for screen readers: there can be several
    property color current: "transparent"
    property bool allowNone: false      // also offers no colour at all: "transparent"
    property string noneText: I18n.t("comment.noFill")
    property bool fromPage: true        // not in a dialog, which covers no page
    property bool withKeys: false       // Shift+1 to Shift+0 pick its colours
    property bool mixed: false          // several things of different colours: none is the current one
    readonly property bool custom: !mixed && current.a > 0 && !choices.some(c => Qt.colorEqual(c.value, current))
    readonly property var choices: CommentTools.colors.concat(preferences.ownColors.map(own => ({ value: own })))
    property int swatchFocus: Qt.StrongFocus
    signal picked(color value)
    function takeFromPage() { pipetteLater.get().start(Window.window) }
    function pickOwn(value) {
        if (!CommentTools.colors.some(c => Qt.colorEqual(c.value, value))) preferences.addOwnColor(value)
        picked(value)
    }

    spacing: Theme.xs
    readonly property int side: Theme.touch ? 36 : 26

    Grid {
        flow: Grid.LeftToRight
        columns: 5
        Repeater {
            model: swatches.choices
            delegate: AbstractButton {
                id: swatch
                required property var modelData
                required property int index
                readonly property string keys: swatches.withKeys && index < CommentTools.colors.length ? "Shift+" + (index + 1) % 10 : ""
                implicitWidth: swatches.side
                implicitHeight: swatches.side
                hoverEnabled: true
                readonly property bool inGroup: true
                focusPolicy: AppState.groupStop(swatch) ? swatches.swatchFocus : swatches.swatchFocus & ~Qt.TabFocus
                Keys.onPressed: (event) => AppState.groupKey(swatch, event, swatch.mirrored)
                text: CommentTools.colorName(modelData.value)
                readonly property bool on: !swatches.mixed && Qt.colorEqual(modelData.value, swatches.current)
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                Accessible.description: keys.length > 0 ? swatches.name + ", " + keys : swatches.name
                Accessible.checked: on
                ToolTip.visible: hovered || visualFocus
                ToolTip.delay: Theme.tipDelay
                ToolTip.text: keys.length > 0 ? I18n.t("comment.colorAndKeys", text, I18n.ltr(keys)) : text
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
        text: swatches.noneText
        readonly property bool on: !swatches.mixed && swatches.current.a === 0
        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.description: swatches.name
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
                    color: Theme.danger
                }
            }
        }
    }
    component SideButton: AtlasIconButton {
        implicitWidth: swatches.side
        implicitHeight: swatches.side
        iconSize: 16
        cornerRadius: Theme.radiusSmall
        focusPolicy: swatches.swatchFocus
        Accessible.description: swatches.name
    }
    Column {
        anchors.verticalCenter: parent.verticalCenter
        SideButton {
            iconName: "color"
            text: I18n.t("comment.moreColors")
            choice: true
            on: swatches.custom
            Rectangle {   // the colour in use when it is none of those shown
                visible: swatches.custom
                anchors { bottom: parent.bottom; bottomMargin: 3; horizontalCenter: parent.horizontalCenter }
                width: 16
                height: 4
                color: swatches.current
                border.width: 1
                border.color: Qt.alpha(Theme.ink, 0.35)
            }
            onClicked: { dialog.selectedColor = swatches.current.a === 0 ? "#ffffff" : swatches.current; dialog.open() }
        }
        SideButton {
            visible: swatches.fromPage
            iconName: "eyedropper"
            text: I18n.t("comment.pickColor")
            onClicked: swatches.takeFromPage()
        }
    }
    Later {
        id: pipetteLater
        ColorPipette { id: pipette; onPicked: (value) => swatches.pickOwn(value) }
    }
    ColorDialog {
        id: dialog
        title: I18n.t("comment.moreColors")
        onAccepted: swatches.pickOwn(selectedColor)
    }
}
