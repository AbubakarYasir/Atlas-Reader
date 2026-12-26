import QtQuick
import QtQuick.Controls.Basic

// How far a longer task has come. Without a known end a short piece runs along the bar;
// where Windows shows no animations the whole bar is filled instead.
ProgressBar {
    id: control
    implicitHeight: 4
    background: Rectangle { implicitHeight: 4; radius: 2; color: Theme.line }
    contentItem: Item {
        implicitHeight: 4
        clip: true
        Rectangle {
            id: done
            property real at: 0
            readonly property bool runs: control.indeterminate && !Theme.reducedMotion
            width: control.indeterminate ? parent.width * (runs ? 0.3 : 1) : control.visualPosition * parent.width
            x: runs ? at * (parent.width + width) - width : control.mirrored ? parent.width - width : 0
            height: parent.height
            radius: 2
            color: Theme.accent
            NumberAnimation on at { running: done.runs && control.visible; from: 0; to: 1; duration: 1400; loops: Animation.Infinite }
        }
    }
}
