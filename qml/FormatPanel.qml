import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes
import Atlas.Reader

// Format panel (Foxit: right side, FOXIT_PARITY §3.8.1): the look of what is selected,
// else of the tool in use. A tool's own look is remembered for the next time.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    signal closeRequested()

    readonly property var info: annotations.selectionInfo
    readonly property bool selected: info.count > 0
    readonly property string tool: selected ? CommentTools.kind(info.kind).style : CommentTools.styleOf(view.tool)
    readonly property bool eraser: !selected && view.tool === ReaderViewport.EraserTool
    readonly property var style: selected ? info : (preferences.toolStyles[tool] || null)
    readonly property bool changeable: selected ? info.editable === true : style !== null || eraser
    readonly property bool hasWidth: ["pencil", "marker", "line", "arrow", "rectangle", "ellipse", "textbox"].indexOf(tool) >= 0
                                     || selected && info.kind === ""
    readonly property bool hasFill: tool === "rectangle" || tool === "ellipse"
    readonly property bool hasDash: hasFill || tool === "line" || tool === "arrow"
    readonly property bool hasText: tool === "typewriter" || tool === "textbox"
    readonly property bool hasOpacity: tool !== "note" && !hasText
    // While the slider moves, only the preview follows; the page changes once.
    property real previewOpacity: opacitySlider.pressed ? opacitySlider.value : (style ? style.opacity : 1)

    function apply(changes) {
        if (!selected) { if (tool.length > 0) preferences.setToolStyle(tool, changes); return }
        if (changes.fontSize !== undefined) view.retype(annotations.selection[0], info.contents, changes.fontSize)
        else annotations.styleSelected(changes)
    }

    color: Theme.panel
    Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: Theme.chromeLine }

    component Caption: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignLeft
        color: Theme.muted
        font.pixelSize: Theme.fontCaption
    }
    component NumberField: AtlasTextField {
        id: field
        property real value: 0
        property real least: 0.25
        property real most: 72
        signal entered(real number)
        implicitWidth: 52
        implicitHeight: (Theme.touch ? 36 : 28) + Theme.scriptExtra
        leftPadding: Theme.sm
        rightPadding: Theme.sm
        horizontalAlignment: TextInput.AlignRight
        LayoutMirroring.enabled: false
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        Binding on text { when: !field.activeFocus; value: String(Math.round(field.value * 100) / 100) }
        function take() {
            const number = parseFloat(text.replace(",", "."))
            if (!isNaN(number)) entered(Math.min(most, Math.max(least, number)))
        }
        onEditingFinished: take()
        Keys.onUpPressed: entered(Math.min(most, value + (value < 4 ? 0.5 : 1)))
        Keys.onDownPressed: entered(Math.max(least, value - (value <= 4 ? 0.5 : 1)))
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.md
            Layout.rightMargin: Theme.xs
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: I18n.t("comment.format")
                color: Theme.ink
                font.pixelSize: Theme.fontBody
            }
            AtlasToolButton {
                iconName: "dismiss"
                text: I18n.t("action.close")
                onClicked: panel.closeRequested()
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.spacing }

        Label {
            Layout.fillWidth: true
            Layout.margins: Theme.md
            visible: !panel.changeable
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignLeft
            text: panel.selected ? I18n.t("comment.refused.readOnly") : I18n.t("comment.formatNothing")
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.md
            visible: panel.changeable
            spacing: Theme.sm

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: panel.selected ? (panel.info.count > 1 ? I18n.t("comment.selectedCount", panel.info.count)
                                                             : I18n.t(CommentTools.kind(panel.info.kind).key))
                                     : panel.view.tool > 0 && CommentTools.entry(panel.view.tool) ? I18n.t(CommentTools.entry(panel.view.tool).key) : ""
                color: Theme.ink
                font.weight: Font.DemiBold
                font.pixelSize: Theme.fontBody
            }

            // preview, on paper
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                visible: !panel.eraser
                color: "#ffffff"
                border.width: 1
                border.color: Theme.controlBorder
                radius: Theme.radiusSmall
                clip: true
                Rectangle {   // highlight, underline or strikeout (first, so the sample is over it)
                    visible: sample.visible && !panel.hasText
                    anchors.horizontalCenter: sample.horizontalCenter
                    readonly property bool area: panel.tool === "highlight" || panel.tool === "areaHighlight"
                    y: area ? sample.y : panel.tool === "strikeout" ? sample.y + sample.height * 0.55 : sample.y + sample.height * 0.88
                    width: sample.width + 4
                    height: area ? sample.height : 2
                    color: panel.style ? panel.style.color : "transparent"
                    opacity: panel.previewOpacity
                }
                Text {
                    id: sample
                    anchors.centerIn: parent
                    visible: panel.hasText || !panel.hasWidth && panel.tool !== "note"
                    text: I18n.t("comment.sample")
                    color: panel.hasText && panel.style ? panel.style.color : "#131313"
                    font.family: "Segoe UI"
                    font.pixelSize: panel.hasText && panel.style ? Math.min(40, panel.style.fontSize * 96 / 72) : 20
                }
                Rectangle {   // a text box's frame, around the sample
                    visible: panel.hasWidth && panel.hasText
                    anchors.centerIn: parent
                    width: sample.width + 16
                    height: Math.min(parent.height - 4, sample.height + 4)
                    color: "transparent"
                    border.width: Math.min(8, Math.max(1, (panel.style ? panel.style.width : 1) * 96 / 72))
                    border.color: panel.style ? panel.style.color : "transparent"
                }
                Shape {   // a line or shape as it will be at 100 %
                    id: figure
                    readonly property real line: Math.min(20, Math.max(1, (panel.style ? panel.style.width : 1) * 96 / 72))
                    readonly property var lengths: panel.style && panel.style.dash ? panel.style.dash.split(" ").map(Number) : []
                    visible: panel.hasDash
                    anchors.centerIn: parent
                    width: panel.hasFill ? 72 : parent.width - Theme.xxl * 2
                    height: panel.hasFill ? 40 : line
                    opacity: panel.previewOpacity
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: panel.style ? panel.style.color : "transparent"
                        strokeWidth: figure.line
                        strokeStyle: figure.lengths.length > 0 ? ShapePath.DashLine : ShapePath.SolidLine
                        dashPattern: figure.lengths.length > 0 ? figure.lengths.concat(figure.lengths.length % 2 ? figure.lengths : [])
                                                                              .map((n) => n * 96 / 72 / figure.line) : [1, 1]
                        capStyle: ShapePath.FlatCap
                        joinStyle: ShapePath.MiterJoin
                        fillColor: panel.hasFill && panel.style && panel.style.fill ? panel.style.fill : "transparent"
                        PathSvg {
                            readonly property real edge: figure.line / 2
                            readonly property real right: figure.width - edge
                            readonly property real bottom: figure.height - edge
                            readonly property real rx: figure.width / 2 - edge
                            readonly property real ry: figure.height / 2 - edge
                            path: panel.tool === "rectangle" ? "M " + edge + " " + edge + " H " + right + " V " + bottom + " H " + edge + " Z"
                                : panel.tool === "ellipse" ? "M " + right + " " + figure.height / 2
                                    + " A " + rx + " " + ry + " 0 1 1 " + edge + " " + figure.height / 2
                                    + " A " + rx + " " + ry + " 0 1 1 " + right + " " + figure.height / 2 + " Z"
                                : "M 0 " + edge + " H " + figure.width
                        }
                    }
                }
                Rectangle {   // a pencil or marker line as thick as it will be at 100 %
                    visible: panel.hasWidth && !panel.hasText && !panel.hasDash
                    anchors.centerIn: parent
                    width: parent.width - Theme.xxl * 2
                    height: Math.min(40, Math.max(1, (panel.style ? panel.style.width : 1) * 96 / 72))
                    radius: height / 2
                    color: panel.style ? panel.style.color : "transparent"
                    opacity: panel.previewOpacity
                }
                Rectangle {
                    visible: panel.tool === "note"
                    anchors.centerIn: parent
                    width: 24; height: 24; radius: Theme.radiusSmall
                    color: panel.style ? panel.style.color : "transparent"
                    border.width: 1
                    border.color: "#515151"
                }
            }

            Caption { visible: !panel.eraser; text: I18n.t("comment.color") }
            ColorSwatches {
                visible: !panel.eraser
                current: panel.style ? panel.style.color : "transparent"
                onPicked: (value) => panel.apply({ color: value })
            }

            Caption { visible: panel.hasWidth || panel.eraser; text: panel.eraser ? I18n.t("comment.eraserSize") : I18n.t("comment.width") }
            RowLayout {
                visible: panel.hasWidth || panel.eraser
                spacing: Theme.xs
                Repeater {
                    model: panel.eraser ? [6, 12, 24, 36] : panel.tool === "marker" ? [6, 12, 18, 24] : [0.5, 1.5, 3, 6]
                    delegate: AbstractButton {
                        id: preset
                        required property real modelData
                        readonly property real now: panel.eraser ? preferences.eraserSize : panel.style ? panel.style.width : 0
                        implicitWidth: Theme.touch ? 40 : 28
                        implicitHeight: (Theme.touch ? 36 : 28)
                        hoverEnabled: true
                        readonly property bool on: Math.abs(now - modelData) < 0.01
                        text: I18n.t("comment.points", modelData)
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: text
                        Accessible.checked: on
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: text
                        onClicked: panel.eraser ? preferences.eraserSize = modelData : panel.apply({ width: modelData })
                        background: Rectangle {
                            radius: Theme.radiusSmall
                            color: preset.on ? Theme.pressed : preset.hovered ? Theme.hover : "transparent"
                            border.width: preset.visualFocus || preset.on && Theme.highContrast ? 2 : preset.on ? 1 : 0
                            border.color: preset.visualFocus ? Theme.focusRing : Theme.controlBorder
                        }
                        contentItem: Item {
                            Rectangle {
                                anchors.centerIn: parent
                                width: panel.eraser ? height : 20
                                height: panel.eraser ? 6 + preset.modelData / 3 : Math.max(1, Math.min(16, preset.modelData * 96 / 72 * (panel.tool === "marker" ? 0.6 : 1)))
                                radius: height / 2
                                color: panel.eraser ? "transparent" : Theme.ink
                                border.width: panel.eraser ? 1 : 0
                                border.color: Theme.ink
                            }
                        }
                    }
                }
                NumberField {
                    value: panel.eraser ? preferences.eraserSize : panel.style ? panel.style.width : 0
                    least: panel.eraser ? 2 : 0.25
                    Accessible.name: panel.eraser ? I18n.t("comment.eraserSize") : I18n.t("comment.width")
                    onEntered: (number) => panel.eraser ? preferences.eraserSize = number : panel.apply({ width: number })
                }
                Label { text: I18n.t("comment.pt"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
            }

            Caption { visible: panel.hasDash; text: I18n.t("comment.lineStyle") }
            RowLayout {
                visible: panel.hasDash
                spacing: Theme.xs
                Repeater {
                    model: [{ dash: "", key: "comment.dash.none" }, { dash: "2 2", key: "comment.dash.short" },
                            { dash: "4 4", key: "comment.dash.medium" }, { dash: "8 4", key: "comment.dash.long" },
                            { dash: "8 3 2 3", key: "comment.dash.dot" }]
                    delegate: AbstractButton {
                        id: pattern
                        required property var modelData
                        implicitWidth: 44
                        implicitHeight: Theme.touch ? 36 : 28
                        hoverEnabled: true
                        readonly property bool on: panel.style !== null && panel.style.dash === modelData.dash
                        text: I18n.t(modelData.key)
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: text
                        Accessible.checked: on
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: Theme.tipDelay
                        ToolTip.text: text
                        onClicked: panel.apply({ dash: modelData.dash })
                        background: Rectangle {
                            radius: Theme.radiusSmall
                            color: pattern.on ? Theme.pressed : pattern.hovered ? Theme.hover : "transparent"
                            border.width: pattern.visualFocus || pattern.on && Theme.highContrast ? 2 : pattern.on ? 1 : 0
                            border.color: pattern.visualFocus ? Theme.focusRing : Theme.controlBorder
                        }
                        contentItem: Item {
                            Row {
                                id: sampleLine
                                readonly property var lengths: pattern.modelData.dash.length > 0 ? pattern.modelData.dash.split(" ").map(Number) : [32, 0]
                                anchors.centerIn: parent
                                width: 32
                                clip: true
                                Repeater {
                                    model: 16
                                    delegate: Rectangle {
                                        required property int index
                                        width: sampleLine.lengths[index % sampleLine.lengths.length]
                                        height: 2
                                        color: index % 2 === 0 ? Theme.ink : "transparent"
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Caption { visible: panel.hasFill; text: I18n.t("comment.fill") }
            ColorSwatches {
                visible: panel.hasFill
                allowNone: true
                current: panel.style && panel.style.fill ? panel.style.fill : "transparent"
                onPicked: (value) => panel.apply({ fill: value })
            }

            AtlasCheckBox {
                visible: panel.eraser
                text: I18n.t("comment.eraserPartial")
                checked: preferences.eraserPartial
                onToggled: preferences.eraserPartial = checked
            }

            Caption { visible: panel.hasText; text: I18n.t("comment.fontSize") }
            RowLayout {
                visible: panel.hasText
                spacing: Theme.xs
                NumberField {
                    value: panel.style && panel.hasText ? panel.style.fontSize : 9
                    least: 4
                    most: 144
                    Accessible.name: I18n.t("comment.fontSize")
                    onEntered: (number) => { if (number !== value) panel.apply({ fontSize: number }) }
                }
                Label { text: I18n.t("comment.pt"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
            }

            Caption { visible: panel.hasOpacity && !panel.eraser; text: I18n.t("comment.opacity") }
            RowLayout {
                Layout.fillWidth: true
                visible: panel.hasOpacity && !panel.eraser
                spacing: Theme.sm
                Slider {
                    id: opacitySlider
                    Layout.fillWidth: true
                    from: 0.1
                    to: panel.tool === "marker" ? 0.9 : 1
                    stepSize: 0.05
                    Accessible.name: I18n.t("comment.opacity")
                    Binding on value { when: !opacitySlider.pressed; value: panel.style ? panel.style.opacity : 1 }
                    onPressedChanged: if (!pressed) panel.apply({ opacity: value })
                    onMoved: if (!pressed) panel.apply({ opacity: value })
                    background: Rectangle {
                        x: opacitySlider.leftPadding
                        y: opacitySlider.topPadding + opacitySlider.availableHeight / 2 - height / 2
                        width: opacitySlider.availableWidth
                        height: 2
                        color: Theme.controlBorder
                    }
                    handle: Rectangle {
                        x: opacitySlider.leftPadding + opacitySlider.visualPosition * (opacitySlider.availableWidth - width)
                        y: opacitySlider.topPadding + opacitySlider.availableHeight / 2 - height / 2
                        implicitWidth: 14
                        implicitHeight: 14
                        radius: 7
                        color: opacitySlider.pressed ? Theme.accent : Theme.raised
                        border.width: opacitySlider.visualFocus ? 2 : 1
                        border.color: opacitySlider.visualFocus ? Theme.focusRing : Theme.ink
                    }
                }
                Label {
                    text: I18n.isolate(Math.round(panel.previewOpacity * 100) + "%")
                    color: Theme.ink
                    font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: 36
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
