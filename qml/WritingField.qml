import QtQuick
import QtQuick.Controls.Basic

// Where the words of a comment or an answer are written, on its card and in its pop-up note.
// It is over when the keyboard goes elsewhere or Esc is pressed: `kept` if anything was
// changed, then `ended`. With `sends` there is a button, and Ctrl+Enter, to send what was
// written; without, Ctrl+Enter is the end too.
TextArea {
    id: field
    property string start: ""           // what it holds until something is written
    property bool sends: false
    signal written(string text)         // with every letter
    signal kept(string text)
    signal ended()
    signal sent(string text)
    signal leaveRequested()             // the keyboard should go back to where it was

    readonly property real room: sendButton.visible ? sendButton.width : 0
    property bool changed: false
    onStartChanged: { if (text !== start) text = start; changed = false }
    Component.onCompleted: text = start
    onTextChanged: if (activeFocus && text !== start) { changed = true; written(text) }
    Component.onDestruction: finish()
    function finish() {
        if (changed) { changed = false; kept(text) }
        ended()
    }
    function send() {
        if (!sends) { finish(); leaveRequested() }
        else if (text.trim().length > 0) sent(text)
    }

    ContextMenu.menu: AtlasTextMenu { id: textMenu; editor: field }
    placeholderTextColor: Theme.muted
    padding: Theme.sm
    leftPadding: Theme.sm + (I18n.rtl ? room : 0)
    rightPadding: Theme.sm + (I18n.rtl ? 0 : room)
    wrapMode: TextEdit.Wrap
    selectByMouse: true
    color: Theme.ink
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.family: I18n.contentFamily(text) || I18n.uiFamily
    Accessible.name: placeholderText
    Accessible.description: sends ? I18n.t("comment.sendKey") : ""
    background: Rectangle {
        radius: Theme.radiusSmall
        color: Theme.raised
        border.width: field.activeFocus ? Theme.fieldFocusLine : 1
        border.color: field.activeFocus ? Theme.focusRing : Theme.controlBorder
    }
    onActiveFocusChanged: if (!activeFocus && !textMenu.visible) finish()
    Keys.onEscapePressed: { finish(); leaveRequested() }
    Keys.onPressed: (event) => {
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier)) { event.accepted = true; send() }
    }
    AtlasIconButton {
        id: sendButton
        visible: field.sends && field.text.trim().length > 0
        anchors { right: parent.right; bottom: parent.bottom; margins: 3 }
        implicitWidth: Theme.touch ? 36 : 24
        implicitHeight: implicitWidth
        iconSize: 14
        cornerRadius: 2
        iconName: "send"
        mirrorIcon: true
        text: I18n.t("comment.send")
        shortcutHint: "Ctrl+Enter"
        onClicked: field.send()
    }
}
