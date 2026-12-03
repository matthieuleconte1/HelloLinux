pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Liste des résultats ; à la racine et requête vide, les « Récents » passent en tuiles dans l'en-tête.
ListView {
    id: list

    implicitHeight: contentHeight + topMargin + bottomMargin
    model: Launcher.items
    currentIndex: Launcher.selected
    clip: true
    interactive: contentHeight > height
    boundsBehavior: Flickable.StopAtBounds
    highlightMoveDuration: 0
    topMargin: Theme.spacing * 0.6
    bottomMargin: Theme.spacing * 0.6

    onCurrentIndexChanged: {
        if (currentIndex < Launcher.tileCount)
            positionViewAtBeginning()
        else
            positionViewAtIndex(currentIndex, ListView.Contain)
    }

    header: RecentTiles {
        width: ListView.view.width
    }

    section.property: "section"
    section.delegate: Text {
        required property string section
        readonly property bool hidden: section === "" || (section === "Récents" && Launcher.tileCount > 0)
        width: ListView.view.width
        height: hidden ? 0 : Theme.sectionHeight
        leftPadding: Theme.padding
        verticalAlignment: Text.AlignBottom
        bottomPadding: Theme.spacing * 0.6
        text: hidden ? "" : section
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallFontSize
    }

    delegate: ResultRow {
        width: ListView.view.width
        onClicked: {
            Launcher.selected = index
            Launcher.activate("primary")
        }
    }
}
