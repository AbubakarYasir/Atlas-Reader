import QtQuick
import QtQuick.Controls.Basic

// A tip with words made for it, in the look of the tips on buttons.
ToolTip {
    id: tip
    property int wide: 320
    delay: Theme.tipDelay
    padding: Theme.sm
    contentWidth: Math.min(Math.ceil(contentItem.implicitWidth), wide)
    contentItem: Text {
        text: tip.text
        font.family: I18n.uiFamily
        font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
        color: Theme.ink
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
    }
    background: TipSurface {}
}
