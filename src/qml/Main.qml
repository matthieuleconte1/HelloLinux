import QtQuick
import QtQuick.Window
import Hello.Core

Window {
    id: window

    width: 720
    height: panel.implicitHeight
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Screen.height / 5
    visible: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: "Hello"

    Panel {
        id: panel
        width: parent.width
        onCloseRequested: window.close()
    }

    Connections {
        target: Launcher
        function onRequestHide(tint) { window.close() }
        function onRequestShow() {
            window.show()
            window.raise()
            window.requestActivate()
        }
    }
}
