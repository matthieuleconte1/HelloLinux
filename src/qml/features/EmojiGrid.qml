import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

Item {
    id: root

    readonly property int count: grid.count
    readonly property int columns: 10
    readonly property var filterChoices: [
        { key: "all", label: "Tout" },
        { key: "emoji", label: "Emoji" },
        { key: "symbols", label: "Symboles" }
    ]

    implicitHeight: Theme.rowHeight * 9

    // Barre supérieure : filtres Tout / Emoji / Symboles et nom du caractère sélectionné.
    Item {
        id: headerBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 38

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 16
            spacing: 10

            Row {
                spacing: 4

                Repeater {
                    model: root.filterChoices

                    Rectangle {
                        required property var modelData
                        readonly property bool active: EmojiHost.filter === modelData.key

                        width: pillLabel.implicitWidth + 18
                        height: 26
                        radius: Theme.radius / 3
                        color: pillMouse.pressed ? Theme.tileSelection
                            : (active ? Theme.selection : (pillMouse.containsMouse ? Theme.surface : "transparent"))
                        border.width: active ? 1 : 0
                        border.color: Theme.accent

                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.hoverMs
                                easing.type: Easing.OutCubic
                            }
                        }

                        Text {
                            id: pillLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: active ? Theme.selectionText : Theme.textDim
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }

                        MouseArea {
                            id: pillMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: EmojiHost.setFilter(modelData.key)
                        }
                    }
                }
            }

            Text {
                visible: EmojiHost.selectedName !== ""
                text: EmojiHost.selectedCode !== ""
                    ? `${EmojiHost.selectedName}  ·  ${EmojiHost.selectedCode}`
                    : EmojiHost.selectedName
                textFormat: Text.PlainText
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.separator
        }
    }

    GridView {
        id: grid
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: headerBar.bottom
        anchors.bottom: parent.bottom
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        topMargin: 8
        bottomMargin: 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Launcher.items
        currentIndex: Launcher.selected
        cellWidth: Math.max(1, Math.floor(width / root.columns))
        cellHeight: cellWidth

        property bool springScroll: false

        function follow() {
            const from = contentY
            positionViewAtIndex(currentIndex, GridView.Contain)
            const to = contentY
            if (!Theme.animations || from === to)
                return
            contentY = from
            springScroll = true
            contentY = to
            springScroll = false
        }

        function scrollToTop() {
            springScroll = false
            positionViewAtBeginning()
            contentY = originY - topMargin
        }

        Component.onCompleted: scrollToTop()
        onCurrentIndexChanged: follow()

        Connections {
            target: Launcher.items
            function onModelReset() {
                grid.scrollToTop()
            }
        }

        Behavior on contentY {
            enabled: grid.springScroll
            SpringAnimation {
                spring: Theme.scrollSpring
                damping: Theme.scrollDamping
                epsilon: Theme.springEpsilon
            }
        }

        delegate: Item {
            id: cell
            required property int index
            required property string iconName

            readonly property bool current: GridView.isCurrentItem

            width: GridView.view.cellWidth
            height: GridView.view.cellHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: 3
                radius: Theme.radius / 2
                color: cellMouse.pressed ? Theme.tileSelection
                    : ((cell.current || cellMouse.containsMouse) ? Theme.selection : "transparent")
                border.width: cell.current ? 1 : 0
                border.color: Theme.accent

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.hoverMs
                        easing.type: Easing.OutCubic
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                text: cell.iconName
                color: Theme.text
                font.pixelSize: Math.max(20, Math.round(cell.width * 0.48))
            }

            MouseArea {
                id: cellMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    Launcher.selected = cell.index
                    Launcher.activate("primary")
                }
            }
        }
    }

    Text {
        anchors.centerIn: grid
        visible: grid.count === 0
        text: Launcher.emptyText
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.rowFontSize
    }
}
