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
    property real offset: Theme.openDistance
    // La carte suit ses changements de taille en ressort, sauf pendant qu'elle s'ouvre (taille posée d'emblée).
    property bool fitting: false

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
        value: panel.height + 2 * window.margin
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

        // Ressort de « morph » quand la largeur change (grille d'applications), de « fit » sinon (motion.py).
        readonly property bool morphing: Math.abs(width - window.targetPanelWidth) > 0.5

        maxPanelHeight: window.targetPanelHeight
        finalWidth: window.targetPanelWidth
        width: window.targetPanelWidth
        height: implicitHeight
        x: window.layered ? Math.round((window.width - width) / 2) : window.margin
        y: restY + window.offset
        opacity: 0
        onCloseRequested: WindowController.hide(false)

        Behavior on width {
            enabled: Theme.animations && window.fitting
            SpringAnimation {
                spring: Theme.morphSpring
                damping: Theme.morphDamping
                epsilon: Theme.springEpsilon
            }
        }
        Behavior on height {
            enabled: Theme.animations && window.fitting
            SpringAnimation {
                spring: panel.morphing ? Theme.morphSpring : Theme.fitSpring
                damping: panel.morphing ? Theme.morphDamping : Theme.fitDamping
                epsilon: Theme.springEpsilon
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

    // Ouverture : la carte descend en se posant, sur le ressort d'ouverture (fondu et glissement, sans échelle).
    ParallelAnimation {
        id: showAnimation
        OpacityAnimator {
            target: panel
            from: 0
            to: 1
            duration: Theme.openMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.openCurve
        }
        NumberAnimation {
            target: window
            property: "offset"
            from: Theme.openDistance
            to: 0
            duration: Theme.openMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.openCurve
        }
    }

    // Fermeture, jouée pendant que WindowController retarde le masquage (hideDelay).
    ParallelAnimation {
        id: hideAnimation
        OpacityAnimator {
            target: panel
            to: 0
            duration: Theme.closeMs
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: window
            property: "offset"
            to: Theme.openDistance / 2
            duration: Theme.closeMs
            easing.type: Easing.InCubic
        }
    }

    // Lancement d'une application (launchEffects) : effacement rapide, la carte ne bouge pas.
    OpacityAnimator {
        id: launchAnimation
        target: panel
        to: 0
        duration: Theme.launchMs
        easing.type: Easing.InCubic
    }

    Connections {
        target: WindowController
        function onShown() {
            hideAnimation.stop()
            launchAnimation.stop()
            window.fitting = false
            panel.opened = true
            panel.reveal()
            if (Theme.animations && Theme.openMs > 0) {
                panel.opacity = 0
                window.offset = Theme.openDistance
                showAnimation.start()
            } else {
                showAnimation.stop()
                panel.opacity = 1
                window.offset = 0
            }
            Qt.callLater(() => {
                if (panel.opened)
                    window.fitting = true
            })
        }
        function onHiding(tint) {
            showAnimation.stop()
            window.fitting = false
            panel.opened = false
            // Lu par WindowController juste après ce signal.
            WindowController.hideDelay = tint ? Theme.launchMs : Theme.closeMs
            if (!Theme.animations || WindowController.hideDelay <= 0) {
                hideAnimation.stop()
                launchAnimation.stop()
                panel.opacity = 0
                return
            }
            if (tint)
                launchAnimation.start()
            else
                hideAnimation.start()
        }
    }
}
