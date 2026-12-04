pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Panneau « Actions » (Ctrl K) : les actions de la ligne sélectionnée, navigables au clavier.
Rectangle {
    id: menu

    property int current: 0
    readonly property var actions: Launcher.actions
    readonly property Item selectedEntry: current >= 0 && current < repeater.count ? repeater.itemAt(current) : null

    signal triggered(string kind)

    function move(delta) {
        current = Math.max(0, Math.min(actions.length - 1, current + delta))
    }

    function triggerCurrent() {
        if (current < actions.length)
            triggered(actions[current].kind)
    }

    function resetSelection() {
        current = 0
        menuGlide.jump()
    }

    onVisibleChanged: resetSelection()
    onActionsChanged: resetSelection()

    implicitWidth: Theme.panelWidth * 0.42
    implicitHeight: column.implicitHeight + Theme.spacing
    radius: Theme.tileRadius
    color: Theme.surface
    border.color: Theme.separator
    border.width: Theme.strokeWidth

    Glide {
        id: menuGlide
        area: menu.selectedEntry
            ? Qt.rect(column.x + menu.selectedEntry.x, column.y + menu.selectedEntry.y,
                      menu.selectedEntry.width, menu.selectedEntry.height)
            : Qt.rect(0, 0, 0, 0)
        shown: menu.selectedEntry !== null

        Loader {
            anchors.fill: parent
            source: Theme.styleComponent("Selection")
            onLoaded: item.selected = true
        }
    }

    Column {
        id: column
        x: Theme.spacing * 0.5
        y: Theme.spacing * 0.5
        width: parent.width - Theme.spacing

        Repeater {
            id: repeater
            model: menu.actions

            delegate: Item {
                id: entry

                required property int index
                required property var modelData

                width: column.width
                height: Theme.rowHeight * 0.85

                Loader {
                    id: selection
                    anchors.fill: parent
                    source: Theme.styleComponent("Selection")
                }

                Binding {
                    target: selection.item
                    property: "hovered"
                    value: mouse.containsMouse && menu.current !== entry.index
                    when: selection.status === Loader.Ready
                }

                Binding {
                    target: selection.item
                    property: "pressed"
                    value: mouse.pressed
                    when: selection.status === Loader.Ready
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.spacing
                    anchors.right: key.left
                    anchors.rightMargin: Theme.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData.title
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.rowFontSize
                    elide: Text.ElideRight
                }

                Keycap {
                    id: key
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData.shortcut
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: menu.triggered(entry.modelData.kind)
                }
            }
        }
    }
}
