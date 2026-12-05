import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

Item {
    id: root

    readonly property int count: listView.count
    property bool filterMenuOpen: false

    readonly property var filterChoices: [
        { key: "all", label: "Tout" },
        { key: "text", label: "Texte" },
        { key: "link", label: "Liens" },
        { key: "image", label: "Images" },
        { key: "files", label: "Fichiers" },
        { key: "color", label: "Couleurs" }
    ]

    implicitHeight: Theme.rowHeight * 9

    Connections {
        target: Launcher
        function onModeChanged() {
            root.filterMenuOpen = false
        }
    }

    // Barre discrète en haut à droite : filtre par type derrière une icône entonnoir.
    Item {
        id: toolbar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 34

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 14
            spacing: 8

            Text {
                text: ClipboardHost.typeFilter === "all"
                    ? "Historique"
                    : `Filtre : ${ClipboardHost.typeFilterLabel}`
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Rectangle {
                id: filterButton
                Layout.preferredHeight: 24
                Layout.preferredWidth: filterButtonRow.implicitWidth + 14
                radius: Theme.radius / 3
                color: filterArea.pressed ? Theme.selection
                    : ((root.filterMenuOpen || ClipboardHost.typeFilter !== "all" || filterArea.containsMouse)
                        ? Theme.surface : "transparent")
                border.width: ClipboardHost.typeFilter !== "all" ? 1 : 0
                border.color: Theme.accent

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.hoverMs
                        easing.type: Easing.OutCubic
                    }
                }

                Row {
                    id: filterButtonRow
                    anchors.centerIn: parent
                    spacing: 5

                    Image {
                        width: 14
                        height: 14
                        anchors.verticalCenter: parent.verticalCenter
                        sourceSize: Qt.size(14, 14)
                        source: `image://hello/symbol/${encodeURIComponent(
                            ClipboardHost.typeFilter !== "all" ? Theme.accent : Theme.textDim
                        )}/hello-filter-symbolic`
                    }

                    Text {
                        visible: ClipboardHost.typeFilter !== "all"
                        anchors.verticalCenter: parent.verticalCenter
                        text: ClipboardHost.typeFilterLabel
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                    }
                }

                MouseArea {
                    id: filterArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.filterMenuOpen = !root.filterMenuOpen
                }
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

    Item {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: toolbar.bottom
        anchors.bottom: parent.bottom

        // Liste groupée par jour à gauche.
        ListView {
            id: listView
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: ClipboardHost.hasSelection ? Math.round(parent.width * 0.54) : parent.width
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

            section.property: "section"
            section.delegate: Text {
                required property string section
                width: ListView.view.width
                height: section !== "" ? 28 : 0
                leftPadding: 18
                bottomPadding: 4
                verticalAlignment: Text.AlignBottom
                text: section
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
            }

            delegate: Item {
                id: clipRow
                required property int index
                required property string title
                required property var accessory
                required property string iconKind
                required property string iconName
                required property string iconColor

                readonly property bool current: ListView.isCurrentItem

                width: ListView.view.width
                height: Theme.rowHeight

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    radius: Theme.radius / 2
                    color: rowMouse.pressed ? Theme.tileSelection
                        : ((clipRow.current || rowMouse.containsMouse) ? Theme.selection : "transparent")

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
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22

                        Rectangle {
                            anchors.fill: parent
                            visible: clipRow.iconKind === "symbol" && clipRow.iconName === "hello-palette-symbolic"
                            radius: Theme.radius / 4
                            color: clipRow.iconColor !== "" ? clipRow.iconColor : Theme.surface
                            border.width: 1
                            border.color: Theme.separator
                        }

                        Image {
                            anchors.fill: parent
                            visible: !(clipRow.iconKind === "symbol" && clipRow.iconName === "hello-palette-symbolic")
                            sourceSize: Qt.size(22, 22)
                            asynchronous: clipRow.iconKind === "image"
                            fillMode: Image.PreserveAspectFit
                            source: {
                                if (clipRow.iconKind === "symbol" && clipRow.iconName === "hello-palette-symbolic")
                                    return ""
                                const name = encodeURIComponent(clipRow.iconName)
                                if (clipRow.iconName === "")
                                    return ""
                                if (clipRow.iconKind === "symbol")
                                    return `image://hello/symbol/${encodeURIComponent(Theme.text)}/${name}`
                                return `image://hello/${clipRow.iconKind}/${name}`
                            }
                        }
                    }

                    Text {
                        text: clipRow.title
                        textFormat: Text.PlainText
                        color: clipRow.current ? Theme.selectionText : Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.rowFontSize
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Image {
                        visible: clipRow.accessory === "Épinglé"
                        Layout.preferredWidth: 13
                        Layout.preferredHeight: 13
                        sourceSize: Qt.size(13, 13)
                        source: `image://hello/symbol/${encodeURIComponent(Theme.textDim)}/hello-pin-symbolic`
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (Launcher.selected === clipRow.index) {
                            Launcher.activate("primary")
                        } else {
                            Launcher.selected = clipRow.index
                        }
                    }
                    onDoubleClicked: {
                        Launcher.selected = clipRow.index
                        Launcher.activate("primary")
                    }
                }
            }
        }

        // Séparateur vertical.
        Rectangle {
            id: divider
            visible: ClipboardHost.hasSelection
            anchors.left: listView.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 12
            anchors.bottomMargin: 12
            width: 1
            color: Theme.separator
        }

        // Aperçu à droite (image, texte, couleur ou fichiers) + nom et date dessous.
        Item {
            id: previewPane
            visible: ClipboardHost.hasSelection
            anchors.left: divider.right
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.margins: 14

            Item {
                id: previewArea
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: metaBox.top
                anchors.bottomMargin: 12

                // Image
                Rectangle {
                    anchors.centerIn: parent
                    visible: ClipboardHost.selectedKind === "image" && previewImage.status === Image.Ready
                    width: Math.min(parent.width, previewImage.paintedWidth)
                    height: Math.min(parent.height, previewImage.paintedHeight)
                    radius: Theme.radius / 2
                    color: Theme.surface
                    clip: true

                    Image {
                        id: previewImage
                        anchors.centerIn: parent
                        width: previewArea.width
                        height: previewArea.height
                        source: ClipboardHost.selectedKind === "image" ? ClipboardHost.selectedImageUrl : ""
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        cache: false
                    }
                }

                // Couleur HEX
                Column {
                    anchors.centerIn: parent
                    visible: ClipboardHost.selectedKind === "color"
                    spacing: 12

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 88
                        height: 88
                        radius: Theme.radius / 2
                        color: ClipboardHost.selectedHexColor !== "" ? ClipboardHost.selectedHexColor : Theme.surface
                        border.width: 1
                        border.color: Theme.separator
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: ClipboardHost.selectedHexColor
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.headingFontSize
                    }
                }

                // Fichiers
                Column {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    visible: ClipboardHost.selectedKind === "files"
                    spacing: 8

                    Repeater {
                        model: ClipboardHost.selectedFiles

                        RowLayout {
                            required property string modelData
                            width: previewArea.width
                            spacing: 8

                            Image {
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                sourceSize: Qt.size(18, 18)
                                source: `image://hello/file/${encodeURIComponent(modelData)}`
                            }

                            Text {
                                text: modelData
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.bodyFontSize
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                            }
                        }
                    }
                }

                // Texte / lien
                Flickable {
                    anchors.fill: parent
                    visible: ClipboardHost.selectedKind === "text" || ClipboardHost.selectedKind === "link"
                    contentWidth: width
                    contentHeight: previewText.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Text {
                        id: previewText
                        width: parent.width
                        text: ClipboardHost.selectedText
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: ClipboardHost.selectedLooksLikeCode ? Theme.fontMono : Theme.fontFamily
                        font.pixelSize: ClipboardHost.selectedLooksLikeCode ? Theme.smallFontSize : Theme.bodyFontSize
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    }
                }
            }

            // Pied d'aperçu : nom + bouton épingler, puis date et détail.
            ColumnLayout {
                id: metaBox
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 3

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: ClipboardHost.selectedTitle
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.bodyFontSize
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        radius: Theme.radius / 3
                        color: pinMouse.pressed ? Theme.selection
                            : ((ClipboardHost.selectedPinned || pinMouse.containsMouse)
                                ? Theme.surface : "transparent")

                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.hoverMs
                                easing.type: Easing.OutCubic
                            }
                        }

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            sourceSize: Qt.size(14, 14)
                            source: `image://hello/symbol/${encodeURIComponent(
                                ClipboardHost.selectedPinned ? Theme.accent : Theme.textDim
                            )}/hello-pin-symbolic`
                        }

                        MouseArea {
                            id: pinMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ClipboardHost.togglePinSelected()
                        }
                    }
                }

                Text {
                    text: ClipboardHost.selectedSource !== ""
                        ? `${ClipboardHost.selectedDateText} · ${ClipboardHost.selectedSource}`
                        : ClipboardHost.selectedDateText
                    textFormat: Text.PlainText
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallFontSize
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    text: ClipboardHost.selectedDetail
                    textFormat: Text.PlainText
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.captionFontSize
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // Message vide si aucun élément ne correspond.
        Text {
            anchors.centerIn: parent
            visible: listView.count === 0
            text: ClipboardHost.typeFilter === "all"
                ? Launcher.emptyText
                : `Aucun élément dans « ${ClipboardHost.typeFilterLabel} »`
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
        }
    }

    // Ferme le menu déroulant lors d'un clic à l'extérieur.
    MouseArea {
        anchors.fill: parent
        visible: root.filterMenuOpen
        z: 9
        onClicked: root.filterMenuOpen = false
    }

    // Menu déroulant du filtre par type (entonnoir).
    Rectangle {
        visible: root.filterMenuOpen
        anchors.top: toolbar.bottom
        anchors.topMargin: 4
        anchors.right: parent.right
        anchors.rightMargin: 12
        width: 152
        height: filterMenuCol.implicitHeight + 12
        radius: Theme.radius / 2
        color: Theme.surface
        border.width: 1
        border.color: Theme.separator
        z: 10

        Column {
            id: filterMenuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 2

            Repeater {
                model: root.filterChoices

                Rectangle {
                    required property var modelData
                    readonly property bool active: ClipboardHost.typeFilter === modelData.key

                    width: parent.width
                    height: 30
                    radius: Theme.radius / 3
                    color: optArea.pressed ? Theme.tileSelection
                        : ((active || optArea.containsMouse) ? Theme.selection : "transparent")

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.hoverMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        color: active ? Theme.accent : Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.bodyFontSize
                    }

                    MouseArea {
                        id: optArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            ClipboardHost.setTypeFilter(modelData.key)
                            root.filterMenuOpen = false
                        }
                    }
                }
            }
        }
    }
}
