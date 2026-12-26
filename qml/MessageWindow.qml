import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// A question or a message in a window of its own, as in Foxit: a sign at the start, the
// words beside it, the buttons below. Children are the buttons; `extra` goes under the words.
DialogWindow {
    id: message
    property string text: ""
    property string detail: ""
    property bool warning: false
    property alias extra: more.data
    default property alias buttons: buttonRow.data

    filledDefault: true
    bodyWidth: 420

    body: ColumnLayout {
        spacing: Theme.lg
        Accessible.role: message.warning ? Accessible.AlertMessage : Accessible.Dialog
        Accessible.name: message.title
        Accessible.description: message.text
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            Layout.bottomMargin: 0
            spacing: Theme.lg
            IconImage {
                Layout.alignment: Qt.AlignTop
                source: Theme.icon(message.warning ? "warning" : "info")
                sourceSize.width: 24
                sourceSize.height: 24
                color: message.warning ? Theme.warning : Theme.muted // the red of the skin would look like an error
            }
            ColumnLayout {
                id: more
                Layout.fillWidth: true
                spacing: Theme.sm
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignLeft
                    color: Theme.ink
                    text: message.text
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignLeft
                    color: Theme.muted
                    text: message.detail
                }
            }
        }
        RowLayout {
            id: buttonRow
            Layout.alignment: Qt.AlignRight
            spacing: Theme.sm
        }
    }
}
