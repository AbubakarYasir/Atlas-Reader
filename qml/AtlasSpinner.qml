import QtQuick
import QtQuick.Controls.Basic

// Something is being read. It shows after a moment, so quick work never flashes it.
BusyIndicator {
    id: control
    property bool busy: false
    property bool late: false
    visible: busy
    running: busy && late
    opacity: running ? 1 : 0
    palette.dark: Theme.muted
    onBusyChanged: late = false
    Timer { interval: Theme.spinnerDelay; running: control.busy; onTriggered: control.late = true }
}
