import QtQuick
import Hello
import Hello.Core

// Champ de recherche : grande typo à empattements, icône d'action après le texte, loupe à droite, filet.
Item {
    id: root

    property alias text: input.text
    signal keyPressed(var event)

    implicitHeight: Theme.fieldHeight

    function forceFocus() {
        input.forceActiveFocus()
    }

    TextInput {
        id: input
        anchors.left: parent.left
        anchors.right: loupe.left
        anchors.leftMargin: Theme.padding
        anchors.rightMargin: Theme.spacing
        anchors.verticalCenter: parent.verticalCenter
        focus: true
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.background
        font.family: Theme.serifFamily
        font.pixelSize: Theme.fieldFontSize
        clip: true
        Keys.onPressed: event => root.keyPressed(event)
        onTextEdited: Launcher.query = text
    }

    Text {
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        visible: input.text === ""
        text: Launcher.placeholder
        color: Theme.placeholder
        font: input.font
        elide: Text.ElideRight
    }

    KindBadge {
        x: input.x + Math.min(input.contentWidth, input.width - width) + Theme.spacing
        anchors.verticalCenter: input.verticalCenter
        visible: input.text !== "" && Launcher.current.glyph !== undefined
            && input.contentWidth + width + Theme.spacing <= input.width
        glyph: Launcher.current.glyph ?? ""
        label: Launcher.current.kindLabel ?? ""
    }

    Image {
        id: loupe
        anchors.right: parent.right
        anchors.rightMargin: Theme.padding
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.glyphSize * 1.2
        height: width
        sourceSize: Qt.size(width * 2, height * 2)
        opacity: 0.45
        source: Theme.glyphSource("hello-search-symbolic")
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.padding
        anchors.rightMargin: Theme.padding
        height: Theme.strokeWidth
        color: Theme.separator
    }

    Connections {
        target: Launcher
        function onQueryChanged() {
            if (input.text !== Launcher.query)
                input.text = Launcher.query
        }
    }
}
