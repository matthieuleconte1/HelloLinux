pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Grille paginée de toutes les applications ; toute la logique de pagination vit dans AppsGrid (C++).
Item {
    id: root

    readonly property int count: AppsGrid.itemCount
    readonly property int columns: Math.max(AppsGrid.columns, 1)
    readonly property int rows: Math.max(AppsGrid.rows, 1)
    readonly property real topMargin: Theme.spacing
    readonly property real bottomMargin: Theme.spacing * 0.6
    readonly property real dotsHeight: AppsGrid.pageCount > 1 ? Theme.spacing * 2.2 : 0
    readonly property real maxHeight: AppsGrid.targetHeight - Theme.fieldHeight - Theme.footerHeight
    readonly property real tileWidth: Math.max(0, (width - 2 * Theme.padding - (columns - 1) * Theme.spacing) / columns)
    readonly property real tileHeight: Math.max(
        0,
        Math.min(
            Theme.tileHeight,
            Math.floor((maxHeight - topMargin - bottomMargin - dotsHeight - (rows - 1) * Theme.spacing) / rows)
        )
    )
    readonly property int visibleRows: AppsGrid.pageCount > 1
        ? rows
        : (count > 0 ? Math.min(rows, Math.ceil(count / columns)) : 0)

    implicitHeight: count > 0
        ? topMargin + visibleRows * tileHeight + Math.max(0, visibleRows - 1) * Theme.spacing + dotsHeight + bottomMargin
        : (Launcher.query === "" ? Theme.footerHeight * 2 : 0)

    function arrive() {
        gridArrival.play(Theme.arriveDelay(0))
    }

    function handleKey(event) {
        const ctrl = Boolean(event.modifiers & Qt.ControlModifier)
        switch (event.key) {
        case Qt.Key_PageUp:
            AppsGrid.turnPage(-1)
            return true
        case Qt.Key_PageDown:
            AppsGrid.turnPage(1)
            return true
        case Qt.Key_Left:
            if (ctrl)
                AppsGrid.turnPage(-1)
            else
                AppsGrid.moveHorizontal(-1)
            return true
        case Qt.Key_Right:
            if (ctrl)
                AppsGrid.turnPage(1)
            else
                AppsGrid.moveHorizontal(1)
            return true
        case Qt.Key_Up:
            AppsGrid.moveVertical(-1)
            return true
        case Qt.Key_Down:
            AppsGrid.moveVertical(1)
            return true
        default:
            return false
        }
    }

    Item {
        id: pagerSlot
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: dots.top
        anchors.topMargin: root.topMargin

        ListView {
            id: pager
            objectName: "appsPager"
            width: parent.width
            height: parent.height
            visible: root.count > 0
            orientation: ListView.Horizontal
            snapMode: ListView.SnapOneItem
            boundsBehavior: Flickable.StopAtBounds
            interactive: AppsGrid.pageCount > 1
            clip: true
            model: AppsGrid.pages

            property bool userDragging: false
            property bool springPage: false

            function goTo(page, animate) {
                if (width <= 0 || count <= 0)
                    return
                const clamped = Math.max(0, Math.min(count - 1, page))
                const target = originX + clamped * width
                if (!animate || !Theme.animations || Math.abs(contentX - target) < 0.5) {
                    springPage = false
                    contentX = target
                    return
                }
                springPage = true
                contentX = target
                springPage = false
            }

            Behavior on contentX {
                enabled: pager.springPage
                SpringAnimation {
                    spring: Theme.pageSpring
                    damping: Theme.pageDamping
                    epsilon: Theme.springEpsilon
                }
            }

            Component.onCompleted: goTo(AppsGrid.currentPage, false)
            onWidthChanged: {
                if (!dragging)
                    goTo(AppsGrid.currentPage, false)
            }

            onDraggingChanged: {
                if (dragging)
                    userDragging = true
            }

            onMovementEnded: {
                if (!userDragging)
                    return
                userDragging = false
                if (width <= 0)
                    return
                const page = Math.round((contentX - originX) / width)
                if (page !== AppsGrid.currentPage)
                    AppsGrid.goToPage(page)
            }

            delegate: Item {
                id: pageItem

                required property var modelData
                readonly property Item selectedTile: {
                    const sel = Launcher.selected
                    const n = tileRepeater.count
                    for (let i = 0; i < n; ++i) {
                        const item = tileRepeater.itemAt(i)
                        if (item && item.modelData.index === sel)
                            return item
                    }
                    return null
                }

                width: pager.width
                height: pager.height

                Glide {
                    id: pageGlide
                    area: pageItem.selectedTile
                        ? Qt.rect(pageGrid.x + pageItem.selectedTile.x, pageGrid.y + pageItem.selectedTile.y,
                                  pageItem.selectedTile.width, pageItem.selectedTile.height)
                        : Qt.rect(0, 0, 0, 0)
                    shown: pageItem.selectedTile !== null

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.tileRadius
                        color: Theme.tileSelection
                        border.color: Theme.cardBorder
                        border.width: Theme.strokeWidth
                    }
                }

                Grid {
                    id: pageGrid
                    x: Theme.padding
                    columns: root.columns
                    spacing: Theme.spacing

                    Repeater {
                        id: tileRepeater
                        model: pageItem.modelData

                        delegate: AppTile {
                            id: appTile

                            required property var modelData

                            width: root.tileWidth
                            height: root.tileHeight
                            tilePadding: Theme.spacing * 1.3
                            titleFontSize: Theme.rowFontSize
                            iconDimension: Theme.iconSize * 1.1
                            title: modelData.title
                            iconKind: modelData.iconKind
                            iconName: modelData.iconName
                            glyph: modelData.glyph
                            running: modelData.running
                            selected: Launcher.selected === modelData.index
                            glided: true
                            onClicked: AppsGrid.activateAt(appTile.modelData.index)
                        }
                    }
                }

                Connections {
                    target: Launcher
                    function onQueryChanged() {
                        pageGlide.jump()
                    }
                }
            }
        }

        Arrival {
            id: gridArrival
            target: pager
        }
    }

    // Un seul récepteur pour les deux axes (un WheelHandler n'en écoute qu'un). Sans bouton accepté,
    // les clics et le glisser passent aux tuiles et au pager.
    MouseArea {
        anchors.fill: pagerSlot
        visible: pager.visible
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            if (event.pixelDelta.x !== 0 || event.pixelDelta.y !== 0)
                AppsGrid.handleWheel(event.pixelDelta.x, event.pixelDelta.y, true)
            else
                AppsGrid.handleWheel(event.angleDelta.x, event.angleDelta.y, false)
            event.accepted = true
        }
    }

    Item {
        id: dots
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.bottomMargin
        height: root.dotsHeight
        visible: AppsGrid.pageCount > 1

        Row {
            anchors.centerIn: parent
            spacing: Theme.spacing * 0.7

            Repeater {
                model: AppsGrid.pageCount

                delegate: Rectangle {
                    id: dot

                    required property int index

                    readonly property bool active: index === AppsGrid.currentPage

                    width: active ? Theme.spacing * 1.8 : Theme.spacing * 0.6
                    height: Theme.spacing * 0.6
                    radius: height / 2
                    color: active ? Theme.text : Theme.placeholder

                    Behavior on width {
                        NumberAnimation {
                            duration: Theme.animationMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.hoverMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -Theme.spacing * 0.5
                        onClicked: AppsGrid.goToPage(dot.index)
                    }
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: root.count === 0 && Launcher.query === ""
        text: Launcher.emptyText
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.rowFontSize
    }

    Connections {
        target: AppsGrid
        function onStateChanged() {
            if (!pager.dragging)
                pager.goTo(AppsGrid.currentPage, true)
        }
    }

    Connections {
        target: Launcher
        function onQueryChanged() {
            gridArrival.settle()
            if (pager.count > 0)
                pager.goTo(0, false)
        }
    }
}
