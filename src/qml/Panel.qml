pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// La carte : champ, résultats (ou vue du mode), pied de page et panneau « Actions ». La hauteur suit le contenu.
// Pendant que la carte change de taille (ressort de Main), l'écran garde sa taille finale et n'est que découpé
// (Pinned de la 2.1) : rien n'est remis en page à chaque image.
Item {
    id: panel

    signal closeRequested()

    property bool actionsOpen: false
    property real maxPanelHeight: Theme.panelHeight
    // Largeur visée (la carte peut être en train de s'élargir vers la grille d'applications).
    property real finalWidth: width
    // Vrai entre l'ouverture et la fermeture : les changements d'écran glissent.
    property bool opened: false
    property int lastDepth: 0

    readonly property real maxContentHeight: maxPanelHeight - Theme.fieldHeight - attachmentBar.height - Theme.footerHeight
    readonly property real contentHeight: results.item ? Math.min(results.item.implicitHeight, maxContentHeight) : 0
    readonly property real baseHeight: field.implicitHeight + attachmentBar.height + contentHeight + message.height
        + footer.implicitHeight
    readonly property real menuHeight: field.implicitHeight + menu.implicitHeight + Theme.spacing * 2
        + footer.implicitHeight

    implicitHeight: actionsOpen ? Math.max(baseHeight, menuHeight) : baseHeight

    // Ouverture complète : les lignes et le pied de page arrivent en cascade.
    function reveal() {
        screenArrival.settle()
        lastDepth = Launcher.depth
        if (results.item && typeof results.item.arrive === "function")
            results.item.arrive()
        footerArrival.play(Theme.arriveDelay(Theme.footerArriveOrder))
    }

    function openActions() {
        if (Launcher.actions.length > 1)
            actionsOpen = true
    }

    function handleMenuKey(event) {
        switch (event.key) {
        case Qt.Key_Up:
            menu.move(-1)
            break
        case Qt.Key_Down:
            menu.move(1)
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            menu.triggerCurrent()
            break
        case Qt.Key_Escape:
            actionsOpen = false
            break
        default:
            actionsOpen = false
            return false
        }
        return true
    }

    function handleKey(event) {
        const ctrl = event.modifiers & Qt.ControlModifier
        const alt = event.modifiers & Qt.AltModifier
        const shift = event.modifiers & Qt.ShiftModifier
        if (event.key === Qt.Key_K && ctrl) {
            if (actionsOpen)
                actionsOpen = false
            else
                openActions()
            event.accepted = true
            return
        }
        if (actionsOpen && handleMenuKey(event)) {
            event.accepted = true
            return
        }
        if (Launcher.handleKey(event.key, event.modifiers, event.isAutoRepeat)) {
            event.accepted = true
            return
        }
        if (results.item && typeof results.item.handleKey === "function" && results.item.handleKey(event)) {
            event.accepted = true
            return
        }
        const tiles = Launcher.tileCount > 0 && field.text === ""
        switch (event.key) {
        case Qt.Key_Up:
            Launcher.move(-1)
            break
        case Qt.Key_Down:
            Launcher.move(1)
            break
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (!tiles)
                return
            Launcher.move(event.key === Qt.Key_Left ? -1 : 1)
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            Launcher.activate(ctrl ? "secondary" : alt ? "tertiary" : shift ? "copy" : "primary")
            break
        case Qt.Key_Escape:
            if (!Launcher.back())
                panel.closeRequested()
            break
        case Qt.Key_Tab:
        case Qt.Key_Backtab:
            Launcher.complete()
            break
        case Qt.Key_Delete:
            if (!shift)
                return
            Launcher.activate("remove")
            break
        case Qt.Key_Backspace:
            if (field.text !== "" || Launcher.mode === "root")
                return
            Launcher.back()
            break
        case Qt.Key_W:
            if (!ctrl)
                return
            panel.closeRequested()
            break
        case Qt.Key_Comma:
            if (!ctrl)
                return
            panel.closeRequested()
            if (typeof SettingsHost !== "undefined")
                SettingsHost.open()
            break
        default:
            return
        }
        event.accepted = true
    }

    // Retient les clics sur la carte (un clic en dehors ferme Hello).
    MouseArea {
        anchors.fill: parent
        onClicked: {
            panel.actionsOpen = false
            field.forceFocus()
        }
    }

    Loader {
        anchors.fill: parent
        source: Theme.styleComponent("Background")
    }

    Column {
        id: content
        width: parent.width

        SearchField {
            id: field
            width: parent.width
            onKeyPressed: event => panel.handleKey(event)
        }

        // Écran découpé à la hauteur courante de la carte.
        Item {
            id: viewport
            width: parent.width
            height: Math.max(0, panel.height - field.height - footerSlot.height)
            clip: true

            Item {
                id: pin
                x: Math.round((viewport.width - width) / 2)
                width: panel.finalWidth
                height: screen.implicitHeight

                Column {
                    id: screen
                    width: parent.width

                    // Pièces jointes de la prochaine demande à l'IA.
                    Item {
                        id: attachmentBar
                        readonly property bool shown: Launcher.mode === "root" && Agent.attachments.length > 0
                        width: parent.width
                        height: shown ? attachmentFlow.implicitHeight + Theme.spacing * 1.4 : 0
                        visible: shown

                        Flow {
                            id: attachmentFlow
                            x: Theme.padding
                            y: Theme.spacing * 0.7
                            width: parent.width - Theme.padding * 2
                            spacing: Theme.spacing * 0.6

                            Repeater {
                                model: Agent.attachments

                                delegate: Attachment {
                                    required property int index
                                    required property var modelData
                                    path: modelData.path
                                    name: modelData.name
                                    image: modelData.image
                                    onRemoveRequested: Agent.detach(index)
                                }
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: Theme.padding
                            anchors.rightMargin: Theme.padding
                            height: Theme.strokeWidth
                            color: Theme.separator
                        }
                    }

                    Loader {
                        id: results
                        width: parent.width
                        height: panel.contentHeight
                        source: Launcher.view.toString() !== "" ? Launcher.view : Qt.resolvedUrl("ResultList.qml")
                    }

                    Text {
                        id: message
                        width: parent.width
                        height: visible ? Theme.footerHeight : 0
                        leftPadding: Theme.padding
                        rightPadding: Theme.padding
                        verticalAlignment: Text.AlignVCenter
                        visible: text !== ""
                        text: results.item?.count === 0 && field.text !== "" ? Launcher.emptyText : ""
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.rowFontSize
                        elide: Text.ElideRight
                    }
                }

                // Changement d'écran : le nouvel écran arrive du côté où l'on va.
                Arrival {
                    id: screenArrival
                    target: screen
                    dy: 0
                    duration: Theme.enterMs
                    curve: Theme.enterCurve
                }
            }
        }
    }

    Item {
        id: footerSlot
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: footer.implicitHeight

        Footer {
            id: footer
            width: parent.width
            height: parent.height
            actionsOpen: panel.actionsOpen
            onActionsRequested: panel.actionsOpen ? panel.actionsOpen = false : panel.openActions()
        }

        Arrival {
            id: footerArrival
            target: footer
        }
    }

    // Panneau « Actions » : il monte de son ancre (le pied de page) en ressort, et s'efface vite en partant.
    Item {
        id: menuSlot
        anchors.right: parent.right
        anchors.bottom: footerSlot.top
        anchors.rightMargin: Theme.padding * 0.6
        anchors.bottomMargin: Theme.spacing * 0.6
        width: menu.implicitWidth
        height: menu.implicitHeight

        ActionsMenu {
            id: menu
            width: parent.width
            height: parent.height
            visible: panel.actionsOpen || menuClosing.running
            enabled: panel.actionsOpen
            onTriggered: kind => {
                panel.actionsOpen = false
                Launcher.activate(kind)
            }
        }

        Arrival {
            id: menuArrival
            target: menu
            dy: Theme.menuDistance
            duration: Theme.menuMs
            curve: Theme.menuCurve
        }

        OpacityAnimator {
            id: menuClosing
            target: menu
            to: 0
            duration: Theme.hoverMs
            easing.type: Easing.InCubic
        }
    }

    onActionsOpenChanged: {
        if (actionsOpen) {
            menuClosing.stop()
            menu.resetSelection()
            menuArrival.play(0)
        } else {
            menuArrival.stop()
            if (Theme.animations && Theme.hoverMs > 0) {
                menuClosing.start()
            } else {
                menuClosing.stop()
                menu.opacity = 0
            }
        }
    }

    // Fichiers glissés sur la carte : joints à la demande pour l'IA.
    DropArea {
        id: dropArea
        anchors.fill: parent
        enabled: Agent.available && Launcher.mode === "root"
        onEntered: drag => {
            if (drag.hasUrls)
                drag.accept(Qt.CopyAction)
            else
                drag.accepted = false
        }
        onDropped: drop => {
            if (drop.hasUrls)
                Agent.dropUrls(drop.urls)
        }
    }

    Rectangle {
        visible: dropArea.containsDrag
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: footerSlot.top
        anchors.bottomMargin: Theme.spacing
        width: dropRow.implicitWidth + Theme.padding * 1.4
        height: Theme.badgeSize + Theme.spacing
        radius: height / 2
        color: Theme.surface
        border.color: Theme.accent
        border.width: Theme.strokeWidth

        Row {
            id: dropRow
            anchors.centerIn: parent
            spacing: Theme.spacing * 0.6

            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.glyphSize
                height: width
                sourceSize: Qt.size(width * 2, height * 2)
                source: Theme.glyphSource("hello-attach-symbolic", Theme.accent)
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: `Joindre à ${Agent.assistantName(0)}`
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
            }
        }
    }

    Connections {
        target: Launcher
        function onQueryChanged() {
            panel.actionsOpen = false
        }
        function onModeChanged() {
            panel.actionsOpen = false
            const forward = Launcher.depth >= panel.lastDepth
            panel.lastDepth = Launcher.depth
            if (!panel.opened) {
                screenArrival.settle()
                return
            }
            screenArrival.dx = (forward ? 1 : -1) * Theme.enterDistance
            screenArrival.play(0)
        }
    }
}
