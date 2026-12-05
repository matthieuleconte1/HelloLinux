pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Liste des résultats ; à la racine et requête vide, les « Récents » passent en tuiles dans l'en-tête.
// La sélection glisse d'une ligne à l'autre et la liste défile en douceur jusqu'à elle (ressorts de Theme).
ListView {
    id: list
    objectName: "resultList"

    // Défilement par ressort : vrai le temps d'écrire la position visée (Behavior on contentY).
    property bool springScroll: false

    // Repositionne tout en haut sans ressort (ouverture, modèle refait, en-tête redimensionné).
    function scrollToTop() {
        springScroll = false
        positionViewAtBeginning()
        contentY = originY - topMargin
    }

    // Ouverture : les lignes visibles arrivent en cascade, tuiles récentes d'abord.
    function arrive() {
        if (currentIndex < Launcher.tileCount || currentIndex <= 0)
            scrollToTop()
        else {
            springScroll = false
            positionViewAtIndex(currentIndex, ListView.Contain)
        }
        const tileRows = headerItem ? headerItem.rowCount : 0
        if (headerItem)
            headerItem.arrive()
        for (let i = 0; i < contentItem.children.length; ++i) {
            const child = contentItem.children[i]
            if (typeof child.arrive === "function" && child.index !== undefined && !child.tiled)
                child.arrive(Theme.arriveDelay(tileRows + Math.max(0, child.index - Launcher.tileCount)))
        }
        if (highlightItem) {
            highlightItem.jump()
            highlightItem.arrive(Theme.arriveDelay(tileRows + Math.max(0, currentIndex - Launcher.tileCount)))
        }
    }

    // Garde la sélection visible, en glissant (SCROLL_SPRING de la 2.1) plutôt qu'en sautant.
    function follow() {
        if (currentIndex < 0) {
            scrollToTop()
            return
        }
        const from = contentY
        if (currentIndex < Launcher.tileCount) {
            positionViewAtBeginning()
            contentY = originY - topMargin
        } else {
            positionViewAtIndex(currentIndex, ListView.Contain)
        }
        const to = contentY
        if (!Theme.animations || from === to)
            return
        contentY = from
        springScroll = true
        contentY = to
        springScroll = false
    }

    implicitHeight: contentHeight + topMargin + bottomMargin
    model: Launcher.items
    currentIndex: Launcher.selected
    clip: true
    interactive: contentHeight > height
    boundsBehavior: Flickable.StopAtBounds
    highlightFollowsCurrentItem: false
    topMargin: Theme.spacing * 0.6
    bottomMargin: Theme.spacing * 0.6

    Component.onCompleted: scrollToTop()
    onCurrentIndexChanged: follow()
    onOriginYChanged: {
        if (!moving && !dragging && (currentIndex < Launcher.tileCount || currentIndex <= 0))
            scrollToTop()
    }

    Behavior on contentY {
        enabled: list.springScroll
        SpringAnimation {
            spring: Theme.scrollSpring
            damping: Theme.scrollDamping
            epsilon: Theme.springEpsilon
        }
    }

    // Liste refaite (frappe, changement de mode) : retour tout en haut et surlignage posé sans glisser.
    Connections {
        target: Launcher.items
        function onModelAboutToBeReset() {
            if (list.highlightItem) {
                list.highlightItem.jump()
                list.highlightItem.settle()
            }
        }
        function onModelReset() {
            list.scrollToTop()
        }
    }

    highlight: Glide {
        id: glide
        readonly property Item row: list.currentItem
        area: row ? Qt.rect(Theme.spacing, row.y, list.width - 2 * Theme.spacing, row.height) : Qt.rect(0, 0, 0, 0)
        shown: row !== null && list.currentIndex >= Launcher.tileCount

        function arrive(delay) {
            glideArrival.play(delay)
        }

        function settle() {
            glideArrival.settle()
        }

        Item {
            id: glideBody
            width: glide.width
            height: glide.height

            Loader {
                id: glideSelection
                anchors.fill: parent
                source: Theme.styleComponent("Selection")
                onLoaded: item.selected = true
            }
        }

        Arrival {
            id: glideArrival
            target: glideBody
        }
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
