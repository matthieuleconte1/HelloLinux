import QtQuick
import Hello

// Icône de l'élément sélectionné dans un carré arrondi cerné, puis pastille grise de son type.
Row {
    id: badge

    property string glyph
    property string label

    spacing: Theme.spacing * 0.6

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.badgeSize
        height: Theme.badgeSize
        radius: Theme.iconRadius
        color: "transparent"
        border.color: Theme.badgeBorder
        border.width: Theme.strokeWidth * 1.5

        Image {
            anchors.centerIn: parent
            width: Theme.badgeSize * 0.62
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            source: Theme.glyphSource(badge.glyph)
        }
    }

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: labelText.implicitWidth + Theme.spacing * 1.2
        height: Theme.badgeSize
        radius: Theme.iconRadius
        color: Theme.badgeBackground
        border.color: Theme.cardBorder
        border.width: Theme.strokeWidth

        Text {
            id: labelText
            anchors.centerIn: parent
            text: badge.label
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: Theme.footerFontSize
        }
    }
}
