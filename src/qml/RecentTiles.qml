pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Requête vide : les récents en grandes tuiles, trois par ligne (icône en haut à gauche, nom en bas).
// Le fond de la tuile choisie glisse d'une tuile à l'autre.
Item {
    id: tiles

    readonly property int columns: 3
    readonly property real tileWidth: (width - 2 * Theme.padding - (columns - 1) * Theme.spacing) / columns
    readonly property int rowCount: Launcher.tileCount > 0 ? Math.ceil(Launcher.tileCount / columns) : 0
    readonly property Item selectedTile: repeater.count > 0 && Launcher.selected < Launcher.tileCount
        ? repeater.itemAt(Launcher.selected) : null

    function arrive() {
        glide.jump()
        glideArrival.play(Theme.arriveDelay(Math.floor(Math.max(0, Launcher.selected) / columns)))
        const n = Math.min(repeater.count, Launcher.tileCount)
        for (let i = 0; i < n; ++i) {
            const item = repeater.itemAt(i)
            if (item && typeof item.arrive === "function")
                item.arrive(Theme.arriveDelay(Math.floor(i / columns)))
        }
    }

    function settle() {
        glideArrival.settle()
        for (let i = 0; i < repeater.count; ++i) {
            const item = repeater.itemAt(i)
            if (item && typeof item.settle === "function")
                item.settle()
        }
    }

    implicitHeight: Launcher.tileCount > 0 ? grid.implicitHeight + Theme.spacing : 0
    visible: Launcher.tileCount > 0

    Glide {
        id: glide
        area: tiles.selectedTile
            ? Qt.rect(grid.x + tiles.selectedTile.x, grid.y + tiles.selectedTile.y, tiles.selectedTile.width,
                      tiles.selectedTile.height)
            : Qt.rect(0, 0, 0, 0)
        shown: tiles.selectedTile !== null

        Item {
            id: glideBody
            width: glide.width
            height: glide.height

            Rectangle {
                anchors.fill: parent
                radius: Theme.tileRadius
                color: Theme.tileSelection
                border.color: Theme.cardBorder
                border.width: Theme.strokeWidth
            }
        }

        Arrival {
            id: glideArrival
            target: glideBody
        }
    }

    Grid {
        id: grid
        x: Theme.padding
        y: Theme.spacing * 0.4
        columns: tiles.columns
        spacing: Theme.spacing

        Repeater {
            id: repeater
            model: Launcher.tileCount > 0 ? Launcher.items : null

            delegate: Item {
                id: slot

                required property int index
                required property string title
                required property string iconKind
                required property string iconName
                required property string glyph

                function arrive(delay) {
                    tileArrival.play(delay)
                }

                function settle() {
                    tileArrival.settle()
                }

                visible: index < Launcher.tileCount
                width: tiles.tileWidth
                height: Theme.tileHeight

                Item {
                    id: tileBody
                    width: slot.width
                    height: slot.height

                    AppTile {
                        id: tile
                        anchors.fill: parent
                        title: slot.title
                        iconKind: slot.iconKind
                        iconName: slot.iconName
                        glyph: slot.glyph
                        selected: Launcher.selected === slot.index
                        glided: true
                        onClicked: {
                            Launcher.selected = slot.index
                            Launcher.activate("primary")
                        }
                    }
                }

                Arrival {
                    id: tileArrival
                    target: tileBody
                }
            }
        }
    }

    Connections {
        target: Launcher.items
        function onModelAboutToBeReset() {
            glide.jump()
            tiles.settle()
        }
    }
}
