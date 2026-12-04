import QtQuick
import Hello
import Hello.Core

// Pied de page : titre de l'écran (ou message éphémère) à gauche, pilule de l'action principale à droite.
Item {
    id: footer

    property bool actionsOpen: false
    signal actionsRequested()

    readonly property var actions: Launcher.actions
    readonly property var primary: actions.length > 0 ? actions[0] : null

    implicitHeight: Theme.footerHeight

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: Theme.padding
        anchors.rightMargin: Theme.padding
        height: Theme.strokeWidth
        color: Theme.separator
    }

    Text {
        anchors.left: parent.left
        anchors.leftMargin: Theme.padding
        anchors.right: pill.left
        anchors.rightMargin: Theme.spacing
        anchors.verticalCenter: parent.verticalCenter
        text: Launcher.flash !== "" ? Launcher.flash : Launcher.title
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.footerFontSize
        elide: Text.ElideRight
    }

    Rectangle {
        id: pill
        anchors.right: parent.right
        anchors.rightMargin: Theme.padding * 0.6
        anchors.verticalCenter: parent.verticalCenter
        visible: footer.primary !== null
        width: content.implicitWidth + Theme.spacing * 1.6
        height: Theme.badgeSize + Theme.spacing * 0.6
        radius: height / 2
        color: Theme.badgeBackground
        border.color: Theme.cardBorder
        border.width: Theme.strokeWidth

        Row {
            id: content
            anchors.centerIn: parent
            spacing: Theme.spacing * 0.6

            Image {
                anchors.verticalCenter: parent.verticalCenter
                visible: source.toString() !== ""
                width: Theme.glyphSize * 0.8
                height: width
                sourceSize: Qt.size(width * 2, height * 2)
                source: Theme.glyphSource(Launcher.current.glyph ?? "")
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: footer.primary?.title ?? ""
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.footerFontSize
            }

            Keycap {
                anchors.verticalCenter: parent.verticalCenter
                text: footer.primary?.shortcut ?? "↵"
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: footer.actions.length > 1
                width: Theme.strokeWidth
                height: Theme.badgeSize * 0.7
                color: Theme.separator
            }

            Text {
                id: actionsLabel
                anchors.verticalCenter: parent.verticalCenter
                visible: footer.actions.length > 1
                text: "Actions"
                color: footer.actionsOpen || actionsMouse.containsMouse ? Theme.text : Theme.textDim
                opacity: actionsMouse.pressed ? 0.7 : 1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.footerFontSize

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.hoverMs
                        easing.type: Easing.OutCubic
                    }
                }

                Behavior on opacity {
                    NumberAnimation {
                        duration: Theme.hoverMs
                        easing.type: Easing.OutCubic
                    }
                }

                MouseArea {
                    id: actionsMouse
                    anchors.fill: parent
                    anchors.margins: -Theme.spacing * 0.5
                    hoverEnabled: true
                    onClicked: footer.actionsRequested()
                }
            }

            Keycap {
                anchors.verticalCenter: parent.verticalCenter
                visible: footer.actions.length > 1
                text: "Ctrl K"
            }
        }
    }
}
