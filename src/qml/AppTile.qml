import QtQuick
import Hello

// Tuile d'application (partagée par les récents et la grille d'applications) : icône en haut à gauche,
// nom à empattements en bas, pastille discrète si l'application tourne.
Rectangle {
    id: tile

    property string title: ""
    property string iconKind: ""
    property string iconName: ""
    property string glyph: ""
    property bool selected: false
    property bool running: false
    property real tilePadding: Theme.padding
    property real titleFontSize: Theme.tileFontSize
    property real iconDimension: Theme.iconSize

    signal clicked()

    radius: Theme.tileRadius
    color: selected || mouse.containsMouse ? Theme.tileSelection : Theme.tileBackground
    border.color: Theme.cardBorder
    border.width: Theme.strokeWidth

    RowIcon {
        x: tile.tilePadding
        y: tile.tilePadding
        width: tile.iconDimension
        height: tile.iconDimension
        boxed: false
        iconKind: tile.iconKind
        iconName: tile.iconName
        glyph: tile.glyph
    }

    Rectangle {
        visible: tile.running
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: tile.tilePadding
        width: Theme.spacing * 0.6
        height: width
        radius: width / 2
        color: Theme.accent
    }

    Text {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: tile.tilePadding
        text: tile.title
        color: Theme.text
        font.family: Theme.serifFamily
        font.pixelSize: tile.titleFontSize
        elide: Text.ElideRight
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: tile.clicked()
    }
}
