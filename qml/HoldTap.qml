import QtQuick

// Press and hold with a finger opens what a right click opens, as everywhere in Windows.
// The item under it forgets the press, so lifting the finger is no click.
TapHandler {
    id: hold
    signal held(point position)
    acceptedDevices: PointerDevice.TouchScreen
    gesturePolicy: TapHandler.DragThreshold
    onLongPressed: {
        const at = hold.point.position
        atlasFrame.letGo(hold.parent)
        hold.held(at)
    }
}
