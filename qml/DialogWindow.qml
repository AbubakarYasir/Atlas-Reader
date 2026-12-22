import QtQuick
import QtQuick.Controls.Basic

// A dialog as its own window (DESIGN.md §5.1): system title bar, owned by the
// main window, modal, moves like any Windows dialog. The main window behind it
// stays visible and is never dimmed.
//
// Written to replace in-window Popups with few changes: a dialog sets
// `body` (was `contentItem`) and `padding`, and calls open() / close(); the window
// takes its size from the content. Esc closes when `closePolicy` allows it.
ApplicationWindow {
    id: win

    property Item body: null
    property Item actions: null // the buttons of a tall window: they stay in view while the body scrolls
    readonly property int actionsHeight: actions ? Math.ceil(actions.implicitHeight) + Theme.md : 0
    property int padding: Theme.md
    property bool filledDefault: false // the default button of a message is filled; in a form it is outlined
    readonly property bool compact: true // small controls and text, like every Windows dialog (AtlasButton, AtlasTextField ...)
    property int closePolicy: Popup.CloseOnEscape
    // Upper bound for the content height before it must scroll; dialogs that
    // scroll their own body read it.
    readonly property int maximumContentHeight: Math.max(240, (Screen.desktopAvailableHeight || 900) - 80)
    signal opened()
    signal closed()
    onVisibleChanged: if (!visible) closed()

    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowSystemMenuHint | Qt.WindowCloseButtonHint
    modality: Qt.ApplicationModal
    color: Theme.raised
    property int bodyWidth: 420
    // Fixed size from the content, like a Windows message dialog.
    property int fittedHeight: body ? Math.min(Math.ceil(body.implicitHeight) + actionsHeight, maximumContentHeight) + padding * 2 : 200
    width: bodyWidth + padding * 2
    height: fittedHeight
    minimumWidth: bodyWidth + padding * 2
    maximumWidth: bodyWidth + padding * 2
    minimumHeight: fittedHeight
    maximumHeight: fittedHeight

    font.family: I18n.uiFamily
    font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
    palette.window: Theme.raised
    palette.windowText: Theme.ink
    palette.base: Theme.raised
    palette.text: Theme.ink
    palette.button: Theme.raised
    palette.buttonText: Theme.ink
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    palette.placeholderText: Theme.muted
    palette.toolTipBase: Theme.raised
    palette.toolTipText: Theme.ink
    LayoutMirroring.enabled: I18n.rtl
    LayoutMirroring.childrenInherit: true

    onBodyChanged: if (body) {
        body.parent = holder.contentItem
        body.x = Qt.binding(() => win.padding)
        body.y = Qt.binding(() => win.padding)
        body.width = Qt.binding(() => win.width - win.padding * 2)
        body.height = Qt.binding(() => Math.max(win.height - win.actionsHeight - win.padding * 2, holder.overflows ? body.implicitHeight : 0))
    }
    onActionsChanged: if (actions) {
        actions.parent = win.contentItem
        actions.x = Qt.binding(() => win.padding)
        actions.y = Qt.binding(() => win.height - win.padding - actions.height)
        actions.width = Qt.binding(() => win.width - win.padding * 2)
    }
    // A body taller than the screen allows scrolls; it is never squeezed.
    Flickable {
        id: holder
        readonly property bool overflows: win.body !== null && Math.ceil(win.body.implicitHeight) + win.actionsHeight > win.maximumContentHeight
        clip: overflows
        anchors.fill: parent
        anchors.bottomMargin: win.actions ? win.actionsHeight + win.padding - Theme.sm : 0
        contentWidth: width
        contentHeight: overflows ? win.body.implicitHeight + win.padding * 2 : height
        interactive: overflows
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AtlasScrollBar { policy: holder.overflows ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
    }
    // Keyboard focus never lands on a control that is scrolled out of view.
    onActiveFocusItemChanged: {
        if (!holder.overflows || !activeFocusItem || activeFocusItem === body) return
        for (let item = activeFocusItem; item; item = item.parent) if (item === actions) return
        const top = activeFocusItem.mapToItem(holder.contentItem, 0, 0).y
        const bottom = top + activeFocusItem.height
        if (top < holder.contentY) holder.contentY = Math.max(0, top - win.padding)
        else if (bottom > holder.contentY + holder.height) holder.contentY = Math.min(holder.contentHeight - holder.height, bottom + win.padding - holder.height)
    }

    function open() {
        if (transientParent) {
            x = transientParent.x + Math.round((transientParent.width - width) / 2)
            y = transientParent.y + Math.round((transientParent.height - height) / 3)
        }
        show()
        raise()
        requestActivate()
        opened()
        // The dialog itself takes focus unless the dialog moved it to a control,
        // so a screen reader announces it on open, as it did as a popup.
        if (body && !activeFocusItem) body.forceActiveFocus()
    }

    Shortcut {
        sequence: "Esc"
        enabled: win.visible && (win.closePolicy & Popup.CloseOnEscape)
        onActivated: win.close()
    }
    // The title bar's close button follows the same rule as Esc.
    onClosing: (close) => { close.accepted = (win.closePolicy & Popup.CloseOnEscape) !== 0 }
}
