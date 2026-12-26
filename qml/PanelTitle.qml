import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The name of a side panel, on a line of its own.
Label {
    Layout.fillWidth: true
    Layout.leftMargin: Theme.md
    Layout.rightMargin: Theme.md
    Layout.topMargin: Theme.xs
    horizontalAlignment: Text.AlignLeft
    color: Theme.ink
    elide: Text.ElideRight
    font.family: I18n.uiFamily
    font.pixelSize: Theme.fontBody
}
