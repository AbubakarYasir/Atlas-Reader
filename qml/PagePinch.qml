import QtQuick

// Two fingers on the page: apart and together zoom around the point between them,
// and moving both moves the page.
PinchHandler {
    required property var view
    target: null
    grabPermissions: PointerHandler.CanTakeOverFromAnything
    onScaleChanged: (delta) => { if (active) view.pinch(delta, centroid.position.x, centroid.position.y, 0, 0) }
    onTranslationChanged: (delta) => { if (active) view.pinch(1, centroid.position.x, centroid.position.y, delta.x, delta.y) }
}
