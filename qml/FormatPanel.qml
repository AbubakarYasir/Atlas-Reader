import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Atlas.Reader

// Format panel (Foxit: right side, FOXIT_PARITY §3.8.1): the look of what is selected,
// else of the tool in use. A tool's own look is remembered for the next time.
Rectangle {
    id: panel

    required property var view          // ReaderViewport
    required property var annotations   // AnnotationDocument
    signal closeRequested()
    signal savedStyleChosen(int index)
    function pickFromPage() { mainColor.takeFromPage() }   // visual QA

    readonly property var info: annotations.selectionInfo
    readonly property bool selected: info.count > 0
    readonly property string tool: selected ? CommentTools.kind(info.kind).style : CommentTools.styleOf(view.tool)
    readonly property bool eraser: !selected && view.tool === ReaderViewport.EraserTool
    readonly property var style: selected ? info : (preferences.toolStyles[tool] || null)
    readonly property bool changeable: selected ? info.editable === true : style !== null || eraser
    // What the look has at all; several selected comments have what all of them share.
    function has(key) { return !eraser && style !== null && style[key] !== undefined }
    readonly property bool words: has("bold")                       // typed on the page
    readonly property bool framed: has("frame")                     // in a box of its own
    readonly property bool hasWidth: ["pencil", "marker", "arc"].indexOf(tool) >= 0 || (words ? framed : has("dash")) || selected && info.kind === ""
    readonly property bool closedEnds: [style ? style.fromEnd : "", style ? style.toEnd : ""].some(end => CommentTools.closedEnds.indexOf(end) >= 0)
    readonly property bool hasFill: has("fill") && (words || !has("toEnd") || closedEnds)
    readonly property bool keeps: !eraser && tool.length > 0 && style !== null // looks can be saved
    readonly property bool hasOpacity: has("opacity")
    // While the slider moves, only the preview follows; the page changes once.
    property real previewOpacity: opacitySlider.pressed ? opacitySlider.value : (style ? style.opacity : 1)

    function apply(changes) {
        if (!selected) { if (tool.length > 0) preferences.setToolStyle(tool, changes); return }
        if (["fontSize", "family", "bold", "italic", "underline", "strikeout", "align", "direction", "spacing"].some(key => changes[key] !== undefined)) view.styleText(changes)
        else annotations.styleSelected(changes)
    }

    readonly property bool arrangeable: selected && changeable && info.movable > 0
    readonly property bool metric: Qt.locale().measurementSystem === Locale.MetricSystem
    readonly property real pointsPerUnit: metric ? 72 / 25.4 : 72
    readonly property string unit: I18n.t(metric ? "comment.unit.mm" : "comment.unit.inch")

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
        readonly property string range: I18n.t("number.range", shown(least), shown(most))
        Accessible.description: range
        AtlasToolTip { id: outside }
        function shown(number) { return String(Math.round(number * 100) / 100) }
        Binding on text {
            when: !field.activeFocus
            restoreMode: Binding.RestoreNone // the number stays when typing begins
            value: field.shown(field.value)
        }
        function set(number) {
            const fitting = Math.min(most, Math.max(least, number))
            if (fitting !== number) outside.show(range, 4000)
            entered(fitting)
            text = shown(value)
        }
        onEditingFinished: {
            if (text === shown(value)) return
            const number = I18n.number(text)
            if (isNaN(number)) text = shown(value)
            else set(number)
        }
        Keys.onUpPressed: set(value + (value < 4 ? 0.5 : 1))
        Keys.onDownPressed: set(value - (value <= 4 ? 0.5 : 1))
    }

    component MeasureField: ColumnLayout {
        property alias caption: name.text
        property alias value: measure.value
        property alias least: measure.least
        signal entered(real number)
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        spacing: 2
        Caption { id: name; elide: Text.ElideRight }
        NumberField {
            id: measure
            Layout.fillWidth: true
            least: panel.metric ? 1 : 0.05
            most: 1440
            Accessible.name: name.text
            onEntered: (number) => parent.entered(number)
        }
    }
    component ArrangeButton: AtlasIconButton {
        implicitWidth: Theme.touch ? 40 : 28
        implicitHeight: Theme.touch ? 36 : 28
        iconSize: 16
        cornerRadius: Theme.radiusSmall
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
            text: !panel.selected ? I18n.t("comment.formatNothing")
                : I18n.t(panel.info.locked === true && panel.info.lockable === true ? "comment.refused.locked" : "comment.refused.readOnly")
            color: Theme.muted
            font.pixelSize: Theme.fontCaption
        }

        AtlasScrollView {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: panel.changeable
            leftPadding: Math.max(Theme.md, Theme.scrollBar)
            rightPadding: leftPadding // the bar never covers a control
            topPadding: Theme.md
            bottomPadding: Theme.md
            ColumnLayout {
                width: scroller.availableWidth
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

                Rectangle {   // on paper, drawn as on the page at 100 %
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    visible: panel.tool.length > 0
                    color: "#ffffff"
                    border.width: 1
                    border.color: Theme.controlBorder
                    radius: Theme.radiusSmall
                    AnnotationSample {
                        anchors.fill: parent
                        anchors.margins: 1
                        inset: 12
                        tool: panel.tool
                        look: panel.style ? Object.assign({}, panel.style, { opacity: panel.previewOpacity }) : ({})
                        words: I18n.t("comment.sample")
                    }
                }

                Caption { visible: panel.keeps; text: I18n.t("comment.savedStyles") }
                Flow {
                    Layout.fillWidth: true
                    visible: panel.keeps
                    spacing: 2
                    Repeater {
                        id: keptStyles
                        function remove(index) {
                            preferences.removeSavedStyle(panel.tool, index)
                            focusAt(index)
                        }
                        function move(index, to) { preferences.moveSavedStyle(panel.tool, index, to); focusAt(to) }
                        function focusAt(index) { Qt.callLater(() => (itemAt(Math.min(index, count - 1)) || saveStyle).forceActiveFocus(Qt.TabFocusReason)) }
                        model: panel.keeps ? (preferences.savedStyles[panel.tool] || []) : []
                        delegate: OptionButton {
                            id: kept
                            required property int index
                            required property var modelData
                            implicitWidth: Theme.touch ? 48 : 40
                            readonly property string keys: I18n.ltr("Shift+" + (index + 1))
                            text: modelData.name ? I18n.t("comment.namedStyle", I18n.content(modelData.name), keys) : I18n.t("comment.savedStyle", index + 1, keys)
                            onClicked: panel.savedStyleChosen(index)
                            Keys.onDeletePressed: keptStyles.remove(index)
                            Keys.onPressed: (event) => {
                                if (event.key === Qt.Key_F2) { event.accepted = true; styleNameLater.get().ask(index); return }
                                if (AppState.isMenuKey(event)) { event.accepted = true; styleMenu.show(kept, index, 0, height) }
                                else AppState.groupKey(kept, event, kept.mirrored)
                            }
                            Rectangle {   // on paper, as on the page
                                anchors { fill: parent; margins: 3 }
                                color: "#ffffff"
                                border.width: 1
                                border.color: Theme.controlBorder
                                radius: Theme.radiusSmall
                                AnnotationSample {
                                    anchors { fill: parent; margins: 1 }
                                    inset: 3
                                    zoom: 0.6
                                    tool: panel.tool
                                    look: kept.modelData
                                    words: "Aa"
                                }
                            }
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: (point) => styleMenu.show(kept, kept.index, point.position.x, point.position.y)
                            }
                            HoldTap { onHeld: (point) => styleMenu.show(kept, kept.index, point.x, point.y) }
                        }
                    }
                    OptionButton {
                        id: saveStyle
                        single: false
                        enabled: (preferences.savedStyles[panel.tool] || []).length < 9
                        iconName: "add"
                        text: I18n.t("comment.saveStyle")
                        onClicked: preferences.saveStyle(panel.tool, panel.style)
                    }
                }

                Caption { visible: panel.words; text: I18n.t("comment.font") }
                AtlasComboBox {
                    Layout.fillWidth: true
                    visible: panel.words
                    name: I18n.t("comment.font")
                    model: CommentTools.fonts
                    value: panel.words ? panel.style.family : ""
                    onChosen: (family) => panel.apply({ family: family })
                }
                Flow {
                    Layout.fillWidth: true
                    visible: panel.words
                    spacing: 2
                    NumberField {
                        value: panel.words ? panel.style.fontSize : 9
                        least: 4
                        most: 144
                        Accessible.name: I18n.t("comment.fontSize")
                        onEntered: (number) => { if (number !== value) panel.apply({ fontSize: number }) }
                    }
                    Label {
                        height: Theme.touch ? 36 : 28
                        leftPadding: Theme.xs
                        rightPadding: Theme.sm
                        verticalAlignment: Text.AlignVCenter
                        text: I18n.t("comment.pt")
                        color: Theme.muted
                        font.pixelSize: Theme.fontCaption
                    }
                    Repeater {
                        model: [{ key: "bold", icon: "text_bold", keys: "Ctrl+B" }, { key: "italic", icon: "text_italic", keys: "Ctrl+I" },
                                { key: "underline", icon: "text_underline", keys: "Ctrl+U" }, { key: "strikeout", icon: "text_strikethrough", keys: "" }]
                        delegate: OptionButton {
                            required property var modelData
                            single: false
                            iconName: modelData.icon
                            text: I18n.t("comment.text." + modelData.key)
                            on: panel.words && panel.style[modelData.key] === true
                            onClicked: panel.apply({ [modelData.key]: !on })
                        }
                    }
                }
                Row {
                    visible: panel.words
                    spacing: 2
                    LayoutMirroring.enabled: false   // left is left in every language
                    Repeater {
                        model: [{ side: "left", icon: "text_align_left" }, { side: "center", icon: "text_align_center" }, { side: "right", icon: "text_align_right" },
                                { side: "justify", icon: "text_align_justify" }]
                        delegate: OptionButton {
                            required property var modelData
                            iconName: modelData.icon
                            text: I18n.t("comment.align." + modelData.side)
                            on: panel.words && panel.style.align === modelData.side
                            onClicked: panel.apply({ align: on ? "" : modelData.side })   // again: back to where the script begins
                        }
                    }
                    Item { width: Theme.sm; height: 1 }
                    Repeater {
                        model: [{ direction: "ltr", icon: "text_direction_horizontal_ltr" }, { direction: "rtl", icon: "text_direction_horizontal_rtl" }]
                        delegate: OptionButton {
                            required property var modelData
                            single: false
                            iconName: modelData.icon
                            text: I18n.t("comment.direction." + modelData.direction)
                            on: panel.words && panel.style.direction === modelData.direction
                            onClicked: panel.apply({ direction: on ? "" : modelData.direction })   // again: as the words say
                        }
                    }
                }
                Caption { visible: panel.words; text: I18n.t("comment.lineSpacing") }
                AtlasComboBox {
                    Layout.preferredWidth: 88
                    visible: panel.words
                    name: I18n.t("comment.lineSpacing")
                    model: CommentTools.lineSpacings.map(times => ({ value: times, label: I18n.ltr(String(times)) }))
                    value: panel.words ? panel.style.spacing : 1
                    onChosen: (times) => panel.apply({ spacing: times })
                }

                Caption { visible: panel.has("icon"); text: I18n.t("comment.noteIcon") }
                Row {
                    visible: panel.has("icon")
                    spacing: 2
                    Repeater {
                        model: CommentTools.noteIcons
                        delegate: OptionButton {
                            id: picture
                            required property string modelData
                            implicitWidth: Theme.touch ? 44 : 36
                            implicitHeight: implicitWidth
                            on: panel.has("icon") && panel.style.icon === modelData
                            text: I18n.t("comment.icon." + modelData)
                            onClicked: panel.apply({ icon: modelData })
                            AnnotationSample {
                                anchors.fill: parent
                                inset: 4
                                tool: "note"
                                look: ({ icon: picture.modelData, color: panel.has("icon") ? panel.style.color : "#ffed00" })
                            }
                        }
                    }
                }

                Caption { visible: !panel.eraser; text: I18n.t(panel.words ? "comment.textColor" : "comment.color") }
                ColorSwatches {
                    id: mainColor
                    name: I18n.t(panel.words ? "comment.textColor" : "comment.color")
                    visible: !panel.eraser
                    current: panel.style ? panel.style.color : "transparent"
                    onPicked: (value) => panel.apply({ color: value })
                }
                Caption { visible: panel.framed; text: I18n.t("comment.borderColor") }
                ColorSwatches {
                    name: I18n.t("comment.borderColor")
                    visible: panel.framed
                    current: panel.framed ? (panel.style.frame.a > 0 ? panel.style.frame : panel.style.color) : "transparent"
                    onPicked: (value) => panel.apply({ frame: value })
                }

                Caption {
                    visible: panel.hasWidth || panel.eraser
                    text: I18n.t(panel.eraser ? "comment.eraserSize" : panel.words ? "comment.borderWidth" : "comment.width")
                }
                RowLayout {
                    visible: panel.hasWidth || panel.eraser
                    spacing: Theme.xs
                    Repeater {
                        model: panel.eraser ? [6, 12, 24, 36] : panel.tool === "marker" ? [6, 12, 18, 24] : [0.5, 1.5, 3, 6]
                        delegate: OptionButton {
                            id: preset
                            required property real modelData
                            readonly property real now: panel.eraser ? preferences.eraserSize : panel.style ? panel.style.width : 0
                            on: Math.abs(now - modelData) < 0.01
                            text: I18n.t("comment.points", modelData)
                            onClicked: panel.eraser ? preferences.eraserSize = modelData : panel.apply({ width: modelData })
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
                    NumberField {
                        value: panel.eraser ? preferences.eraserSize : panel.style ? panel.style.width : 0
                        least: panel.eraser ? 2 : 0.25
                        Accessible.name: I18n.t(panel.eraser ? "comment.eraserSize" : panel.words ? "comment.borderWidth" : "comment.width")
                        onEntered: (number) => panel.eraser ? preferences.eraserSize = number : panel.apply({ width: number })
                    }
                    Label { text: I18n.t("comment.pt"); color: Theme.muted; font.pixelSize: Theme.fontCaption }
                }

                Caption { visible: panel.has("dash"); text: I18n.t("comment.lineStyle") }
                Flow {
                    Layout.fillWidth: true
                    visible: panel.has("dash")
                    spacing: 2
                    Repeater {
                        // The Cloud tool always draws clouds; a shape on the page can be either.
                        model: (panel.selected || panel.tool !== "cloud" ? CommentTools.dashes : []).concat(panel.has("cloud") ? CommentTools.clouds : [])
                        delegate: OptionButton {
                            id: pattern
                            required property var modelData
                            readonly property bool cloudy: modelData.cloud !== undefined
                            implicitWidth: Theme.touch ? 44 : 36
                            on: panel.has("dash") && (cloudy ? panel.style.cloud === modelData.cloud : !(panel.style.cloud > 0) && panel.style.dash === modelData.dash)
                            text: I18n.t(modelData.key)
                            onClicked: panel.apply(cloudy ? { cloud: modelData.cloud, dash: "" } : panel.has("cloud") ? { cloud: 0, dash: modelData.dash } : { dash: modelData.dash })
                            AnnotationSample {
                                anchors.fill: parent
                                inset: pattern.cloudy ? 8 : 4
                                zoom: pattern.cloudy ? 0.4 : 1 // whole bumps in a small button
                                tool: pattern.cloudy ? "cloud" : "line"
                                look: Object.assign({ color: Theme.ink, width: pattern.cloudy ? 2 : 1.5 }, pattern.modelData)
                            }
                        }
                    }
                }

                Caption { visible: panel.has("fromEnd"); text: I18n.t(panel.has("toEnd") ? "comment.lineEnds" : "comment.pointerEnd") }
                RowLayout {
                    Layout.fillWidth: true
                    visible: panel.has("fromEnd")
                    spacing: Theme.sm
                    LayoutMirroring.enabled: false
                    Repeater {
                        model: ["fromEnd", "toEnd"]
                        delegate: AtlasComboBox {
                            required property string modelData
                            Layout.fillWidth: true
                            visible: panel.has(modelData)
                            pictures: true
                            name: I18n.t("comment." + modelData)
                            model: CommentTools.lineEnds(modelData, Theme.ink)
                            value: panel.has(modelData) ? panel.style[modelData] : "none"
                            onChosen: (end) => panel.apply({ [modelData]: end })
                        }
                    }
                }

                Caption { visible: panel.hasFill; text: I18n.t("comment.fill") }
                ColorSwatches {
                    name: I18n.t("comment.fill")
                    visible: panel.hasFill
                    allowNone: true
                    current: panel.hasFill ? panel.style.fill : "transparent"
                    onPicked: (value) => panel.apply({ fill: value })
                }

                AtlasCheckBox {
                    visible: panel.eraser
                    text: I18n.t("comment.eraserPartial")
                    checked: preferences.eraserPartial
                    onToggled: preferences.eraserPartial = checked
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
                        Binding on value {
                            when: !opacitySlider.pressed
                            restoreMode: Binding.RestoreNone // it goes on from where it is
                            value: panel.style ? panel.style.opacity : 1
                        }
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

                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; visible: panel.arrangeable; color: Theme.spacing }
                RowLayout {
                    Layout.fillWidth: true
                    visible: panel.arrangeable && (panel.view.selectionSizable || panel.view.selectionTurnable)
                    spacing: Theme.sm
                    MeasureField {
                        caption: I18n.t("comment.sizeWidth", panel.unit)
                        visible: panel.view.selectionSizable
                        enabled: panel.view.selectionSize.width > 0
                        value: panel.view.selectionSize.width / panel.pointsPerUnit
                        onEntered: (number) => panel.view.sizeSelection(number * panel.pointsPerUnit, panel.view.selectionSize.height)
                    }
                    MeasureField {
                        caption: I18n.t("comment.sizeHeight", panel.unit)
                        visible: panel.view.selectionSizable
                        enabled: panel.view.selectionSize.height > 0
                        value: panel.view.selectionSize.height / panel.pointsPerUnit
                        onEntered: (number) => panel.view.sizeSelection(panel.view.selectionSize.width, number * panel.pointsPerUnit)
                    }
                    MeasureField {   // pencil and lines keep no angle: they turn by this much
                        caption: I18n.t("comment.turnBy")
                        visible: panel.view.selectionTurnable
                        least: -360
                        value: panel.view.selectionTurn
                        onEntered: (number) => panel.view.turnSelection(number - panel.view.selectionTurn)
                    }
                }

                Caption { visible: panel.arrangeable; text: I18n.t("comment.centerOnPage") }
                Row {
                    visible: panel.arrangeable
                    spacing: 2
                    LayoutMirroring.enabled: false
                    Repeater {
                        model: CommentTools.pageCenters
                        delegate: ArrangeButton {
                            required property var modelData
                            iconName: modelData.icon
                            text: I18n.t(modelData.key)
                            onClicked: panel.annotations.alignSelected(modelData.how, true)
                        }
                    }
                }
                Caption { visible: panel.arrangeable; text: I18n.t("comment.align") }
                Row {
                    visible: panel.arrangeable
                    spacing: 2
                    LayoutMirroring.enabled: false
                    Repeater {
                        model: CommentTools.aligns
                        delegate: ArrangeButton {
                            required property var modelData
                            enabled: panel.info.movable > 1 && panel.info.page >= 0
                            iconName: modelData.icon
                            text: I18n.t("comment.align." + modelData.how)
                            onClicked: panel.annotations.alignSelected(modelData.how)
                        }
                    }
                }
                Caption { visible: panel.arrangeable; text: I18n.t("comment.distribute") }
                Row {
                    visible: panel.arrangeable
                    spacing: 2
                    LayoutMirroring.enabled: false
                    Repeater {
                        model: [{ down: false, key: "comment.distributeAcross", icon: "align_space_evenly_horizontal" }, { down: true, key: "comment.distributeDown", icon: "align_space_evenly_vertical" }]
                        delegate: ArrangeButton {
                            required property var modelData
                            enabled: panel.info.movable > 2 && panel.info.page >= 0
                            iconName: modelData.icon
                            text: I18n.t(modelData.key)
                            onClicked: panel.annotations.distributeSelected(modelData.down)
                        }
                    }
                }
            }
        }
        Item { Layout.fillHeight: true; visible: !panel.changeable }
    }

    Later {
        id: styleNameLater
        NameDialog {
            id: styleName
            transientParent: panel.Window.window
            title: I18n.t("comment.nameStyleTitle")
            placeholder: I18n.t("comment.styleNumber", index + 1)
            property int index: 0
            readonly property var look: (preferences.savedStyles[panel.tool] || [])[index] || {}
            function ask(at) { index = at; askName(look.name || "") }
            onNamed: (name) => { preferences.nameSavedStyle(panel.tool, index, name); keptStyles.focusAt(index) }
            Rectangle {
                width: 40; height: 28; radius: Theme.radiusSmall
                color: "#ffffff"
                border.width: 1
                border.color: Theme.controlBorder
                AnnotationSample { anchors { fill: parent; margins: 1 } inset: 3; zoom: 0.6; tool: panel.tool; look: styleName.look; words: "Aa" }
            }
        }
    }
    AtlasMenu {
        id: styleMenu
        property int index: -1
        function show(from, at, x, y) { index = at; popup(from, x, y) }
        AtlasMenuItem { iconName: "edit"; text: I18n.t("comment.nameStyle") + "\tF2"; onTriggered: styleNameLater.get().ask(styleMenu.index) }
        AtlasMenuItem {
            enabled: styleMenu.index > 0
            text: I18n.t("comment.styleEarlier")
            onTriggered: keptStyles.move(styleMenu.index, styleMenu.index - 1)
        }
        AtlasMenuItem {
            enabled: styleMenu.index < keptStyles.count - 1
            text: I18n.t("comment.styleLater")
            onTriggered: keptStyles.move(styleMenu.index, styleMenu.index + 1)
        }
        AtlasMenuSeparator {}
        AtlasMenuItem { iconName: "delete"; text: I18n.t("comment.removeStyle") + "\tDel"; onTriggered: keptStyles.remove(styleMenu.index) }
    }
}
