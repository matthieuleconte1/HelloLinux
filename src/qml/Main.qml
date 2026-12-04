import QtQuick
import QtQuick.Window
import Hello
import Hello.Core

// Ouverte, fermée et placée par WindowController (C++). Avec layer-shell, la fenêtre couvre l'écran et la
// carte est placée dedans ; sinon la fenêtre a la taille de la carte et de son ombre.
Window {
    id: window

    readonly property bool layered: WindowController.layerShell
    readonly property bool appsMode: Launcher.mode === "apps"
    readonly property real margin: Theme.shadowMargin
    readonly property real targetPanelWidth: appsMode ? AppsGrid.targetWidth : Theme.panelWidth
    readonly property real targetPanelHeight: appsMode ? AppsGrid.targetHeight : Theme.panelHeight
    readonly property int screenWidth: Screen.width
    readonly property int screenHeight: Screen.height
    property real offset: Theme.slide

    function syncScreenSize() {
        if (screenWidth > 0 && screenHeight > 0)
            AppsGrid.setScreenSize(screenWidth, screenHeight)
    }

    Component.onCompleted: syncScreenSize()
    onScreenWidthChanged: syncScreenSize()
    onScreenHeightChanged: syncScreenSize()

    // Avec layer-shell, la taille vient du compositeur (ancrée aux quatre bords).
    Binding on width {
        when: !window.layered
        value: panel.width + 2 * window.margin
    }
    Binding on height {
        when: !window.layered
        value: panel.implicitHeight + 2 * window.margin
    }
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: "Hello"

    // Clic à côté de la carte : on referme.
    MouseArea {
        anchors.fill: parent
        onPressed: mouse => {
            const inside = mouse.x >= panel.x && mouse.x < panel.x + panel.width
                && mouse.y >= panel.y && mouse.y < panel.y + panel.height
            if (inside)
                mouse.accepted = false
            else
                WindowController.hide(false, true)
        }
    }

    Panel {
        id: panel
        objectName: "panel"

        readonly property real restY: !window.layered ? window.margin
            : (WindowController.position === "center" || window.appsMode)
                ? Math.max(Theme.panelMinTop, Math.round((window.height - height) / 2))
                : Math.max(Theme.panelMinTop, Math.round(window.height * Theme.panelUpperFraction))

        maxPanelHeight: window.targetPanelHeight
        width: window.targetPanelWidth
        height: implicitHeight
        x: window.layered ? Math.round((window.width - width) / 2) : window.margin
        y: restY + window.offset
        opacity: 0
        onCloseRequested: WindowController.hide(false)

        Behavior on width {
            NumberAnimation {
                duration: Theme.animationMs
                easing.type: Easing.OutCubic
            }
        }
    }

    Binding {
        target: WindowController
        property: "panelRect"
        value: Qt.rect(panel.x, panel.restY, panel.width, panel.height)
    }

    Binding {
        target: WindowController
        property: "panelRadius"
        value: Theme.radius
    }

    Binding {
        target: WindowController
        property: "hideDelay"
        value: Theme.animationMs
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

    // Jouée pendant que WindowController retarde le masquage (hideDelay).
    ParallelAnimation {
        id: hideAnimation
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

    Connections {
        target: WindowController
        function onShown() {
            hideAnimation.stop()
            panel.opacity = 0
            window.offset = Theme.slide
            showAnimation.start()
        }
        function onHiding(tint) {
            showAnimation.stop()
            hideAnimation.start()
        }
    }
}
