import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

// Text button with optional leading icon. kind: "secondary" (default),
// "primary", "quiet" or "danger". docs/DESIGN.md §5.
Button {
    id: control

    property string kind: highlighted ? "primary" : (flat ? "quiet" : "secondary")
    property string iconName: ""
    property bool mirrorIcon: false
    // In a window of its own a command is small, and the default one is outlined, as in Foxit and Windows.
    readonly property bool compact: Window.window?.compact === true
    readonly property bool outlined: compact && kind === "primary" && !Window.window.filledDefault

    implicitHeight: compact ? Theme.dialogControlHeight : Theme.controlHeight
    implicitWidth: Math.max(compact && text.length > 0 ? Theme.dialogButtonWidth : implicitHeight, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: text.length > 0 ? Theme.md : Theme.sm
    rightPadding: text.length > 0 ? Theme.md : Theme.sm
    topPadding: 0
    bottomPadding: 0
    spacing: Theme.sm
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    // Enter presses the focused button, as Space does (Windows convention).
    function press(event) { if (!event.isAutoRepeat) clicked() }
    Keys.onReturnPressed: event => press(event)
    Keys.onEnterPressed: event => press(event)
    font.family: I18n.uiFamily
    font.pixelSize: compact ? Window.window.font.pixelSize : Theme.fontBody
    Accessible.name: text

    icon.source: iconName.length > 0 ? Theme.icon(iconName) : ""
    readonly property int iconSide: compact ? 16 : Theme.iconSize
    icon.width: iconSide
    icon.height: iconSide
    icon.color: contentColor

    readonly property color contentColor: !enabled
        ? (Theme.highContrast ? Theme.ink : Qt.alpha(Theme.ink, 0.38))
        : kind === "primary" && !outlined ? Theme.accentText
        : kind === "danger" ? Theme.danger
        : Theme.ink

    // Icon and label stay centred when the button is wider than they are
    // (OK / Cancel / Apply share a minimum width).
    contentItem: Item {
        id: content
        // The natural width comes from the label itself, never from the row it
        // is laid out in: a label sized from the row it widens collapses to zero.
        readonly property real iconSpace: control.iconName.length > 0
            ? control.icon.width + (control.text.length > 0 ? control.spacing : 0) : 0
        implicitWidth: iconSpace + Math.ceil(label.implicitWidth)
        implicitHeight: row.implicitHeight
    Row {
        id: row
        anchors.centerIn: parent
        spacing: control.spacing
        IconImage {
            visible: control.iconName.length > 0
            anchors.verticalCenter: parent.verticalCenter
            source: control.icon.source
            sourceSize.width: control.icon.width
            sourceSize.height: control.icon.height
            color: control.icon.color
            mirror: control.mirrored && (control.mirrorIcon || Theme.turnsRound(control.iconName))
        }
        Text {
            id: label
            objectName: "buttonLabel"
            anchors.verticalCenter: parent.verticalCenter
            text: control.text
            font: control.font
            color: control.contentColor
            elide: Text.ElideRight
            width: Math.min(Math.ceil(implicitWidth), Math.max(0, content.width - content.iconSpace))
            visible: text.length > 0
        }
    }
    }

    background: Rectangle {
        implicitHeight: control.implicitHeight
        radius: Theme.radiusControl
        color: {
            if (!control.enabled) return control.kind === "primary" && !control.outlined ? Qt.alpha(Theme.accent, 0.35) : "transparent"
            if (control.kind === "primary" && !control.outlined) return control.down ? Qt.darker(Theme.accent, 1.12) : control.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent
            if (control.kind === "danger") return control.down ? Theme.pressed : control.hovered ? Theme.dangerSoft : "transparent"
            if (control.down) return Theme.pressed
            if (control.hovered || control.checked) return Theme.hover
            return control.kind === "quiet" ? "transparent" : Theme.raised
        }
        // The filled button wears its ring outside, where the fill can't hide it.
        Rectangle {
            visible: control.visualFocus && control.kind === "primary" && !control.outlined
            anchors.fill: parent
            anchors.margins: -4
            radius: parent.radius + 4
            color: "transparent"
            border.width: 2
            border.color: Theme.focusRing
        }
        readonly property bool ringed: control.visualFocus && (control.kind !== "primary" || control.outlined)
        border.width: ringed ? 2 : Theme.highContrast || control.outlined ? 1 : (control.kind === "secondary" || control.kind === "danger" ? 1 : 0)
        border.color: ringed ? Theme.focusRing
            : control.outlined && control.enabled ? Theme.accent
            : control.kind === "danger" ? Theme.dangerBorder
            : Theme.dark && !Theme.highContrast ? Qt.alpha(Theme.controlBorder, 0.6) : Theme.line
        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }
}
