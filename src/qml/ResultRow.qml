import QtQuick
import Hello
import Hello.Core

// Une ligne : icône, titre blanc puis sous-titre gris sur la même ligne, type aligné à droite. Le surlignage de la
// sélection glisse sous les lignes (ResultList) ; ici, seulement le survol.
Item {
    id: row

    required property int index
    required property string title
    required property var subtitle
    required property var accessory
    required property string iconKind
    required property string iconName
    required property string glyph
    required property string kindTitle
    required property var checked

    signal clicked()

    readonly property bool current: ListView.isCurrentItem
    readonly property bool tiled: index < Launcher.tileCount

    // Arrivée en cascade (ouverture) : seul le contenu bouge, la ligne reste où la liste l'a posée.
    function arrive(delay) {
        arrival.play(delay)
    }

    visible: !tiled
    height: tiled ? 0 : Theme.rowHeight

    Arrival {
        id: arrival
        target: body
    }

    Item {
        id: body
        width: row.width
        height: row.height

        Loader {
            id: selection
            anchors.fill: parent
            anchors.leftMargin: Theme.spacing
            anchors.rightMargin: Theme.spacing
            source: Theme.styleComponent("Selection")
        }

        Binding {
            target: selection.item
            property: "hovered"
            value: mouse.containsMouse && !row.current
            when: selection.status === Loader.Ready
        }

        Binding {
            target: selection.item
            property: "pressed"
            value: mouse.pressed
            when: selection.status === Loader.Ready
        }

        RowIcon {
            id: icon
            x: Theme.padding
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.iconSize
            height: Theme.iconSize
            iconKind: row.iconKind
            iconName: row.iconName
            glyph: row.glyph
        }

        Text {
            id: titleText
            anchors.left: icon.right
            anchors.leftMargin: Theme.spacing * 1.2
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, typeText.x - x - Theme.spacing * 2)
            text: row.title
            color: row.current ? Theme.selectionText : Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
            elide: Text.ElideRight
        }

        Text {
            anchors.left: titleText.right
            anchors.leftMargin: Theme.spacing * 0.6
            anchors.right: typeText.left
            anchors.rightMargin: Theme.spacing * 1.2
            anchors.baseline: titleText.baseline
            text: row.subtitle ?? ""
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
            elide: Text.ElideRight
        }

        Text {
            id: typeText
            anchors.right: parent.right
            anchors.rightMargin: Theme.padding
            anchors.baseline: titleText.baseline
            text: row.checked === true ? "✓" : (row.accessory ?? row.kindTitle)
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: row.clicked()
    }
}
