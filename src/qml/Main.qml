import QtQuick
import QtQuick.Window
import Hello.Core

// Ouverte, fermée et placée par WindowController (C++). Avec layer-shell, la fenêtre couvre l'écran et la
// carte est placée dedans ; sinon la fenêtre a la taille de la carte.
Window {
    id: window

    readonly property bool layered: WindowController.layerShell
    readonly property int minTop: 24

    // Avec layer-shell, la taille vient du compositeur (ancrée aux quatre bords).
    Binding on width {
        when: !window.layered
        value: panel.width
    }
    Binding on height {
        when: !window.layered
        value: panel.implicitHeight
    }
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: "Hello"

    // Clic à côté de la carte : on referme.
    MouseArea {
        anchors.fill: parent
        enabled: window.layered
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

        width: 720
        x: window.layered ? Math.round((window.width - width) / 2) : 0
        y: !window.layered ? 0
            : WindowController.position === "center" ? Math.max(window.minTop, Math.round((window.height - height) / 2))
            : Math.max(window.minTop, Math.round(window.height * 0.18))
        height: implicitHeight
        onCloseRequested: WindowController.hide(false)
    }

    Binding {
        target: WindowController
        property: "panelRect"
        value: Qt.rect(panel.x, panel.y, panel.width, panel.height)
    }

    Binding {
        target: WindowController
        property: "panelRadius"
        value: panel.radius
    }
}
