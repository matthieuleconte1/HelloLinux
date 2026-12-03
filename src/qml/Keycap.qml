import QtQuick
import Hello

// Raccourci clavier en petites lettres grises (« ↵ », « Ctrl K »).
Rectangle {
    property alias text: label.text

    implicitWidth: Math.max(label.implicitWidth + Theme.spacing * 0.8, height)
    implicitHeight: Theme.badgeSize * 0.8
    radius: Theme.iconRadius * 0.7
    color: Theme.badgeBackground

    Text {
        id: label
        anchors.centerIn: parent
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallFontSize
    }
}
