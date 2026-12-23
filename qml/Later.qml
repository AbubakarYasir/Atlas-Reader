import QtQuick

// A window, panel or menu that is made when it is needed for the first time. A book has a
// dozen windows, six panels and a hundred menu rows, and opening it must not wait for those nobody looks at.
Loader {
    id: later
    default property Component part
    property bool wanted: false     // a panel: it is on the screen now
    active: false
    sourceComponent: part
    onWantedChanged: if (wanted) active = true
    Component.onCompleted: if (wanted) active = true
    onLoaded: {
        if (item.transientParent === null) item.transientParent = Window.window // it stays over the window it is about
        if (item.parent === null) item.parent = later                           // a menu
    }
    function get() {
        active = true
        return item
    }
}
