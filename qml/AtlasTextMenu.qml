import QtQuick
import QtQuick.Controls.Basic

// Right-click in anything that can be typed in, with the commands Windows shows there.
AtlasMenu {
    id: menu
    required property var editor
    readonly property bool marked: editor.selectedText.length > 0
    AtlasMenuItem { text: I18n.t("action.undo") + "\tCtrl+Z"; iconName: "arrow_undo"; applies: !menu.editor.readOnly; enabled: menu.editor.canUndo; onTriggered: menu.editor.undo() }
    AtlasMenuItem { text: I18n.t("action.redo") + "\tCtrl+Y"; iconName: "arrow_redo"; applies: !menu.editor.readOnly; enabled: menu.editor.canRedo; onTriggered: menu.editor.redo() }
    AtlasMenuSeparator {}
    AtlasMenuItem { text: I18n.t("action.cut") + "\tCtrl+X"; iconName: "cut"; applies: !menu.editor.readOnly; enabled: menu.marked; onTriggered: menu.editor.cut() }
    AtlasMenuItem { text: I18n.t("action.copy") + "\tCtrl+C"; iconName: "copy"; enabled: menu.marked; onTriggered: menu.editor.copy() }
    AtlasMenuItem { text: I18n.t("action.paste") + "\tCtrl+V"; iconName: "clipboard"; applies: !menu.editor.readOnly; enabled: menu.drawn && menu.editor.canPaste; onTriggered: menu.editor.paste() }
    AtlasMenuItem { text: I18n.t("action.delete") + "\tDel"; iconName: "delete"; applies: !menu.editor.readOnly; enabled: menu.marked; onTriggered: menu.editor.remove(menu.editor.selectionStart, menu.editor.selectionEnd) }
    AtlasMenuSeparator {}
    AtlasMenuItem { text: I18n.t("action.selectAll") + "\tCtrl+A"; enabled: menu.editor.length > 0; onTriggered: menu.editor.selectAll() }
}
