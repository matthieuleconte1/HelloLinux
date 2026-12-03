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

            delegate: Rectangle {
                id: tile

                required property int index
                required property string title
                required property string iconKind
                required property string iconName
                required property string glyph

                readonly property bool current: Launcher.selected === index

                visible: index < Launcher.tileCount
                width: tiles.tileWidth
                height: Theme.tileHeight
                radius: Theme.tileRadius
                color: current || mouse.containsMouse ? Theme.tileSelection : Theme.tileBackground
                border.color: Theme.cardBorder
                border.width: Theme.strokeWidth

                RowIcon {
                    x: Theme.padding
                    y: Theme.padding
                    width: Theme.iconSize
                    height: Theme.iconSize
                    boxed: false
                    iconKind: tile.iconKind
                    iconName: tile.iconName
                    glyph: tile.glyph
                }

                Text {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: Theme.padding
                    text: tile.title
                    color: Theme.text
                    font.family: Theme.serifFamily
                    font.pixelSize: Theme.tileFontSize
                    elide: Text.ElideRight
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        Launcher.selected = tile.index
                        Launcher.activate("primary")
                    }
                }
            }
        }
    }
}
