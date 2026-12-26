import QtQuick
import QtQuick.Controls.Basic

// Qt shares one tip among all buttons. It takes the look of the help card.
Item {
    id: tips
    readonly property ToolTip tip: ToolTip.toolTip
    Component { id: tipPaper; TipSurface {} }
    Component {
        id: tipWords
        Text {
            text: tips.tip.text
            font.family: I18n.uiFamily
            font.pixelSize: Theme.fontMenu + (I18n.rtl ? 1 : 0)
            color: Theme.ink
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
        }
    }
    Component.onCompleted: {
        tip.background = tipPaper.createObject(tips)
        tip.contentItem = tipWords.createObject(tips)
        tip.contentItem.parent = tip.background.parent // Qt moves only the paper there by itself
        tip.padding = Theme.sm
        tip.width = Qt.binding(() => Math.min(360, tip.implicitWidth))
    }
}
