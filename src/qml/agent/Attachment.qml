import QtQuick
import Hello

// Pièce jointe : vignette (image) ou icône du type de fichier, nom, et × pour la retirer.
Rectangle {
    id: chip

    property string path
    property string name
    property bool image: false
    property bool removable: true

    signal removeRequested()

    implicitWidth: row.implicitWidth + Theme.spacing * 1.2
    implicitHeight: Theme.badgeSize + Theme.spacing * 0.6
    radius: Theme.tileRadius
    color: Theme.badgeBackground
    border.color: Theme.cardBorder
    border.width: Theme.strokeWidth

    Row {
        id: row
        anchors.centerIn: parent
        spacing: Theme.spacing * 0.5

        Image {
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.badgeSize
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            fillMode: Image.PreserveAspectCrop
            source: `image://hello/${chip.image ? "image" : "file"}/${encodeURIComponent(chip.path)}`
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, Theme.panelWidth * 0.3)
            text: chip.name
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallFontSize
            elide: Text.ElideMiddle
        }

        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.removable
            width: Theme.glyphSize * 0.7
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            opacity: closeMouse.containsMouse ? 1 : 0.55
            source: Theme.glyphSource("hello-close-symbolic")

            MouseArea {
                id: closeMouse
                anchors.fill: parent
                anchors.margins: -Theme.spacing * 0.4
                hoverEnabled: true
                onClicked: chip.removeRequested()
            }
        }
    }
}
