import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Settings that belong together in a window: a thin frame with its name set into
// the line, as in Foxit and other Windows programs. What it holds is laid out in a column.
GroupBox {
    id: group
    default property alias content: column.data
    property alias contentSpacing: column.spacing

    Layout.fillWidth: true
    padding: Theme.md
    topPadding: Math.ceil(caption.implicitHeight) + Theme.xs
    bottomPadding: Theme.md
    Accessible.role: Accessible.Grouping
    Accessible.name: title

    label: Label {
        id: caption
        x: group.mirrored ? group.width - width - Theme.sm : Theme.sm
        leftPadding: Theme.xs
        rightPadding: Theme.xs
        text: group.title
        color: Theme.ink
        Accessible.ignored: true // the group says it
        background: Rectangle { color: Theme.raised }
    }
    background: Rectangle {
        y: Math.round(caption.implicitHeight / 2)
        width: group.width
        height: group.height - y
        color: "transparent"
        radius: Theme.radiusSmall
        border.width: 1
        border.color: Theme.highContrast ? Theme.ink : Theme.line
    }
    contentItem: ColumnLayout {
        id: column
        spacing: 2
    }
}
