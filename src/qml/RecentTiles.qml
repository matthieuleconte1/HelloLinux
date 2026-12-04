pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Requête vide : les récents en grandes tuiles, trois par ligne (icône en haut à gauche, nom en bas).
Item {
    id: tiles

    readonly property int columns: 3
    readonly property real tileWidth: (width - 2 * Theme.padding - (columns - 1) * Theme.spacing) / columns

    implicitHeight: Launcher.tileCount > 0 ? grid.implicitHeight + Theme.spacing : 0
    visible: Launcher.tileCount > 0

    Grid {
        id: grid
        x: Theme.padding
        y: Theme.spacing * 0.4
        columns: tiles.columns
        spacing: Theme.spacing

        Repeater {
            model: Launcher.tileCount > 0 ? Launcher.items : null

            delegate: AppTile {
                id: tile

                required property int index
                required title
                required iconKind
                required iconName
                required glyph

                visible: index < Launcher.tileCount
                width: tiles.tileWidth
                height: Theme.tileHeight
                selected: Launcher.selected === index
                onClicked: {
                    Launcher.selected = tile.index
                    Launcher.activate("primary")
                }
            }
        }
    }
}
