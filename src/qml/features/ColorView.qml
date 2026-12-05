import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

Item {
    id: root

    readonly property int count: listView.count

    implicitHeight: Theme.rowHeight * 9

    ListView {
        id: listView
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Math.round(parent.width * 0.48)
        model: Launcher.items
        currentIndex: Launcher.selected
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        topMargin: 6
        bottomMargin: 8

        property bool springScroll: false

        function follow() {
            const from = contentY
            positionViewAtIndex(currentIndex, ListView.Contain)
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
                listView.scrollToTop()
            }
        }

        Behavior on contentY {
            enabled: listView.springScroll
            SpringAnimation {
                spring: Theme.scrollSpring
                damping: Theme.scrollDamping
                epsilon: Theme.springEpsilon
            }
        }

        delegate: Item {
            id: colorRow
            required property int index
            required property string itemId
            required property string title
            required property var subtitle
            required property string iconName
            required property string iconColor

            readonly property bool current: ListView.isCurrentItem
            readonly property bool isPicker: itemId === "pick"

            width: ListView.view.width
            height: Theme.rowHeight

            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                radius: Theme.radius / 2
                color: rowArea.pressed ? Theme.tileSelection
                    : ((colorRow.current || rowArea.containsMouse) ? Theme.selection : "transparent")

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.hoverMs
                        easing.type: Easing.OutCubic
                    }
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 16
                spacing: 10

                Item {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24

                    Image {
                        anchors.fill: parent
                        visible: colorRow.isPicker
                        sourceSize: Qt.size(24, 24)
                        source: colorRow.isPicker
                            ? `image://hello/symbol/${encodeURIComponent(colorRow.iconColor)}/${encodeURIComponent(colorRow.iconName)}`
                            : ""
                    }

                    Rectangle {
                        anchors.fill: parent
                        visible: !colorRow.isPicker
                        radius: Theme.radius / 3
                        color: colorRow.iconColor !== "" ? colorRow.iconColor : Theme.surface
                        border.width: 1
                        border.color: Theme.separator
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: colorRow.title
                        textFormat: Text.PlainText
                        color: colorRow.current ? Theme.selectionText : Theme.text
                        font.family: colorRow.isPicker ? Theme.fontFamily : Theme.fontMono
                        font.pixelSize: Theme.rowFontSize
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        visible: (colorRow.subtitle ?? "") !== ""
                        text: colorRow.subtitle ?? ""
                        textFormat: Text.PlainText
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: {
                    if (colorRow.isPicker || Launcher.selected === colorRow.index) {
                        Launcher.selected = colorRow.index
                        Launcher.activate("primary")
                    } else {
                        Launcher.selected = colorRow.index
                    }
                }
                onDoubleClicked: {
                    Launcher.selected = colorRow.index
                    Launcher.activate("primary")
                }
            }
        }
    }

    Rectangle {
        id: divider
        anchors.left: listView.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        width: 1
        color: Theme.separator
    }

    Item {
        id: detailPane
        anchors.left: divider.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 16

        // Invite quand la ligne Pipette est sélectionnée.
        Column {
            anchors.centerIn: parent
            visible: !ColorHost.hasSelectedColor
            spacing: 10
            width: parent.width

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 36
                height: 36
                sourceSize: Qt.size(36, 36)
                source: `image://hello/symbol/${encodeURIComponent(Theme.accent)}/hello-eyedropper-symbolic`
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: "Capturer une couleur à l'écran"
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.subtitleFontSize
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: "Appuyez sur ↵ pour ouvrir la pipette, ou tapez un code HEX / RGB / HSL"
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                wrapMode: Text.WordWrap
            }
        }

        // Aperçu d'une couleur et formats copiables.
        ColumnLayout {
            anchors.fill: parent
            visible: ColorHost.hasSelectedColor
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 72
                    radius: Theme.radius / 2
                    color: ColorHost.selectedHex !== "" ? ColorHost.selectedHex : Theme.surface
                    border.width: 1
                    border.color: Theme.separator
                }

                Text {
                    text: ColorHost.selectedHex
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.displayFontSize
                    font.weight: Font.Medium
                    Layout.fillWidth: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4

                Repeater {
                    model: ColorHost.selectedFormats

                    Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        radius: Theme.radius / 3
                        color: fmtMouse.pressed ? Theme.selection : (fmtMouse.containsMouse ? Theme.surface : "transparent")

                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.hoverMs
                                easing.type: Easing.OutCubic
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 10

                            Text {
                                Layout.preferredWidth: 64
                                text: modelData.name
                                color: Theme.textDim
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.smallFontSize
                            }

                            Text {
                                text: modelData.value
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.smallFontSize
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        MouseArea {
                            id: fmtMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ColorHost.copyFormat(modelData.value)
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }
        }
    }
}
