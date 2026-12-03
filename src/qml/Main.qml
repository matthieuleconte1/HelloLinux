import QtQuick
import QtQuick.Window
import Hello
import Hello.Core

Window {
    id: window

    readonly property real margin: Theme.shadowMargin
    property real offset: Theme.slide
    property bool wasActive: false

    width: Theme.panelWidth + 2 * margin
    height: panel.implicitHeight + 2 * margin
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Screen.height / 5 - margin
    visible: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: "Hello"

    onActiveChanged: {
        if (active)
            wasActive = true
        else if (wasActive && visible)
            Launcher.requestHide(false)
    }

    // Clic en dehors de la carte : Hello se ferme.
    MouseArea {
        anchors.fill: parent
        onClicked: Launcher.requestHide(false)
    }

    Panel {
        id: panel
        objectName: "panel"
        x: window.margin
        y: window.margin + window.offset
        width: Theme.panelWidth
        height: implicitHeight
        opacity: 0
        onCloseRequested: Launcher.requestHide(false)
    }

    ParallelAnimation {
        id: showAnimation
        NumberAnimation {
            target: panel
            property: "opacity"
            to: 1
            duration: Theme.animationMs
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: window
            property: "offset"
            to: 0
            duration: Theme.animationMs
            easing.type: Easing.OutCubic
        }
    }

    SequentialAnimation {
        id: hideAnimation
        ParallelAnimation {
            NumberAnimation {
                target: panel
                property: "opacity"
                to: 0
                duration: Theme.animationMs
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: window
                property: "offset"
                to: Theme.slide
                duration: Theme.animationMs
                easing.type: Easing.InCubic
            }
        }
        ScriptAction {
            script: {
                window.wasActive = false
                window.close()
            }
        }
    }

    function appear() {
        hideAnimation.stop()
        panel.opacity = 0
        window.offset = Theme.slide
        showAnimation.start()
    }

    Component.onCompleted: appear()

    Connections {
        target: Launcher
        function onRequestHide(tint) {
            if (!window.visible || hideAnimation.running)
                return
            showAnimation.stop()
            hideAnimation.start()
        }
        function onRequestShow() {
            window.show()
            window.raise()
            window.requestActivate()
            window.appear()
        }
    }
}
