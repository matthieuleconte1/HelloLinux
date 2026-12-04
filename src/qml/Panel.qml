import QtQuick
import Hello
import Hello.Core

// La carte : champ, résultats (ou vue du mode), pied de page et panneau « Actions ». La hauteur suit le contenu.
Item {
    id: panel

    signal closeRequested()

    property bool actionsOpen: false
    property real maxPanelHeight: Theme.panelHeight

    readonly property real maxContentHeight: maxPanelHeight - Theme.fieldHeight - Theme.footerHeight
    readonly property real contentHeight: results.item ? Math.min(results.item.implicitHeight, maxContentHeight) : 0
    readonly property real baseHeight: field.implicitHeight + contentHeight + message.height + footer.implicitHeight
    readonly property real menuHeight: field.implicitHeight + menu.implicitHeight + Theme.spacing * 2
        + footer.implicitHeight

    implicitHeight: actionsOpen ? Math.max(baseHeight, menuHeight) : baseHeight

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
        if (Launcher.handleKey(event.key, event.modifiers)) {
            event.accepted = true
            return
        }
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

    Footer {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        actionsOpen: panel.actionsOpen
        onActionsRequested: panel.actionsOpen ? panel.actionsOpen = false : panel.openActions()
    }

    ActionsMenu {
        id: menu
        anchors.right: parent.right
        anchors.bottom: footer.top
        anchors.rightMargin: Theme.padding * 0.6
        anchors.bottomMargin: Theme.spacing * 0.6
        visible: panel.actionsOpen
        onTriggered: kind => {
            panel.actionsOpen = false
            Launcher.activate(kind)
        }
    }

    Connections {
        target: Launcher
        function onQueryChanged() {
            panel.actionsOpen = false
        }
        function onModeChanged() {
            panel.actionsOpen = false
        }
    }
}
