import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import Atlas.Reader

// A drop-down list. `model` is a list of { value, label } and, for pictures, { tool, look }
// (AnnotationSample). `value` is what is chosen now; `chosen` says what the reader picked.
ComboBox {
    id: control
    property var value
    property bool pictures: false       // closed, it shows only the picture
    property string name: ""            // for screen readers, and the tooltip of a picture
    property bool opensByKey: false     // a row is a command: the arrows open the list and choose nothing yet
    signal chosen(var value)
    Keys.onPressed: (event) => {
        event.accepted = opensByKey && !popup.visible && !event.modifiers && (event.key === Qt.Key_Down || event.key === Qt.Key_Up)
        if (event.accepted) popup.open()
    }

    textRole: "label"
    valueRole: "value"
    currentIndex: model.findIndex(row => row.value === value)
    // Something that is not in the list, such as a font this computer lacks.
    displayText: currentIndex >= 0 ? currentText : value === undefined ? "" : String(value)
    implicitHeight: Window.window?.compact === true ? Theme.dialogControlHeight : (Theme.touch ? 36 : 28) + Theme.scriptExtra
    leftPadding: Theme.sm
    rightPadding: Theme.sm
    spacing: Theme.xs
    font.pixelSize: Theme.fontCaption + (I18n.rtl ? 1 : 0)
    hoverEnabled: true
    onActivated: index => chosen(model[index].value)
    Accessible.name: name
    Accessible.description: displayText
    ToolTip.visible: pictures && !popup.visible && (hovered || visualFocus)
    ToolTip.delay: Theme.tipDelay
    ToolTip.text: name + ": " + displayText

    contentItem: Item {
        Text {
            anchors.fill: parent
            anchors.rightMargin: control.indicator.width + control.spacing // the left side in Arabic and Urdu
            visible: !control.pictures
            text: control.displayText
            font: control.font
            color: Theme.ink
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignLeft
            elide: Text.ElideRight
        }
        AnnotationSample {
            anchors.verticalCenter: parent.verticalCenter
            x: control.mirrored ? control.indicator.width : 0
            width: parent.width - control.indicator.width
            height: 20
            inset: 5
            visible: control.pictures && control.currentIndex >= 0
            tool: visible ? control.model[control.currentIndex].tool : ""
            look: visible ? control.model[control.currentIndex].look : ({})
        }
    }
    indicator: IconImage {
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: (control.height - height) / 2
        source: Theme.icon("chevron_down")
        sourceSize.width: 12
        sourceSize.height: 12
        color: Theme.ink
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled ? Theme.raised : Theme.panel
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.focusRing : control.hovered ? Theme.ink : Theme.controlBorder
    }
    delegate: ItemDelegate {
        id: row
        required property int index
        required property var modelData
        width: ListView.view ? ListView.view.width : 0
        implicitHeight: Theme.menuRowMinimum
        padding: 0
        leftPadding: Theme.sm
        rightPadding: Theme.sm
        highlighted: control.highlightedIndex === index
        Accessible.role: Accessible.ListItem
        Accessible.name: modelData.label
        Accessible.selected: control.currentIndex === index
        contentItem: Row {
            spacing: Theme.sm
            layoutDirection: control.mirrored ? Qt.RightToLeft : Qt.LeftToRight
            AnnotationSample {
                anchors.verticalCenter: parent.verticalCenter
                visible: row.modelData.tool !== undefined
                width: 56
                height: 20
                inset: 5
                tool: row.modelData.tool || ""
                look: row.modelData.look || ({})
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: row.availableWidth - (row.modelData.tool !== undefined ? 56 + Theme.sm : 0)
                text: row.modelData.label
                font.family: control.font.family
                font.pixelSize: control.font.pixelSize
                font.weight: control.currentIndex === row.index ? Font.DemiBold : Font.Normal
                color: Theme.ink
                horizontalAlignment: Text.AlignLeft
                elide: Text.ElideRight
            }
        }
        background: Rectangle {
            radius: Theme.radiusSmall
            color: row.highlighted ? Theme.hover : "transparent"
            border.width: Theme.highContrast && row.highlighted ? 1 : 0
            border.color: Theme.ink
        }
    }
    popup: Popup {
        y: control.height
        width: Math.max(control.width, control.pictures ? 200 : 0)
        height: Math.min(contentItem.implicitHeight + 2 * padding, 320)
        margins: Theme.sm
        padding: Theme.xs
        background: TipSurface {}
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            interactive: contentHeight > height
            ScrollBar.vertical: AtlasScrollBar {}
        }
    }
}
