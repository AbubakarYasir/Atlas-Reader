import QtQuick

// The small icon button of panels and bars that lie beside the page.
AtlasIconButton {
    implicitWidth: Theme.toolButton
    implicitHeight: Theme.toolButton
    iconSize: Theme.touch ? Theme.iconSize : 16
    cornerRadius: Theme.radiusSmall
}
