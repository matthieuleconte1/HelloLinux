import QtQuick
import Hello

// Icône d'une ligne ou d'une tuile : vraie icône pour une app, sinon icône fine dans un carré arrondi.
Item {
    id: icon

    property string iconKind
    property string iconName
    property string glyph
    property bool boxed: true

    readonly property bool themed: iconKind === "theme" && iconName !== ""

    Rectangle {
        anchors.fill: parent
        visible: !icon.themed && icon.boxed
        radius: Theme.iconRadius
        color: Theme.tileBackground
        border.color: Theme.cardBorder
        border.width: Theme.strokeWidth
    }

    Image {
        anchors.centerIn: parent
        width: icon.themed ? parent.width : parent.width * (icon.boxed ? 0.62 : 0.8)
        height: width
        sourceSize: Qt.size(width * 2, height * 2)
        fillMode: Image.PreserveAspectFit
        source: icon.themed ? `image://hello/theme/${encodeURIComponent(icon.iconName)}`
            : Theme.glyphSource(icon.glyph)
    }
}
