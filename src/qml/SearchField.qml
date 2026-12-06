import QtQuick
import Hello
import Hello.Core

// Champ de recherche : grande typo à empattements, icône d'action après le texte, loupe à droite, filet.
Item {
    id: root

    property alias text: input.text
    signal keyPressed(var event)

    readonly property bool agentThinking: Launcher.mode === "agent" && Agent.thinking
    readonly property bool showAgentTools: Launcher.mode === "root" && Agent.available
        && (input.text === "" || Agent.attachments.length > 0)

    implicitHeight: Theme.fieldHeight

    function forceFocus() {
        input.forceActiveFocus()
    }

    TextInput {
        id: input
        anchors.left: parent.left
        anchors.right: tools.left
        anchors.leftMargin: Theme.padding
        anchors.rightMargin: Theme.spacing
        anchors.verticalCenter: parent.verticalCenter
        focus: true
        readOnly: root.agentThinking
        opacity: root.agentThinking ? 0 : 1
        cursorVisible: !root.agentThinking
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.background
        font.family: Theme.serifFamily
        font.pixelSize: Theme.fieldFontSize
        clip: true
        cursorDelegate: SmoothCursor {}
        Keys.onPressed: event => root.keyPressed(event)
        onTextEdited: Launcher.query = text
    }

    // Pendant que l'IA travaille, sa demande remplace la saisie ; le champ garde le focus pour Échap / Ctrl W.
    Text {
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        visible: root.agentThinking
        text: Agent.request
        color: Theme.text
        font.family: Theme.serifFamily
        font.pixelSize: Theme.fieldFontSize * 0.85
        elide: Text.ElideRight
    }

    Text {
        id: placeholderText
        objectName: "searchPlaceholder"
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        visible: !root.agentThinking && input.text === ""
        text: Launcher.mode === "root" && Agent.attachments.length > 0
            ? (Agent.attachments.length === 1
                ? `Que doit faire ${Agent.assistantName(0)} avec ce fichier ?`
                : `Que doit faire ${Agent.assistantName(0)} avec ces fichiers ?`)
            : Launcher.placeholder
        color: Theme.placeholder
        font: input.font
        elide: Text.ElideRight
    }

    KindBadge {
        x: input.x + Math.min(input.contentWidth, input.width - width) + Theme.spacing
        anchors.verticalCenter: input.verticalCenter
        visible: !root.agentThinking && input.text !== "" && Launcher.current.glyph !== undefined
            && input.contentWidth + width + Theme.spacing <= input.width
        glyph: Launcher.current.glyph ?? ""
        label: Launcher.current.kindLabel ?? ""
    }

    Row {
        id: tools
        anchors.right: parent.right
        anchors.rightMargin: Theme.padding
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.spacing

        Row {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.agentThinking && Agent.runAttachments.length > 0
            spacing: Theme.spacing * 0.3

            Image {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.glyphSize
                height: width
                sourceSize: Qt.size(width * 2, height * 2)
                opacity: 0.65
                source: Theme.glyphSource("hello-attach-symbolic")
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: `${Agent.runAttachments.length}`
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
            }
        }

        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.showAgentTools
            width: Theme.glyphSize * 1.1
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            opacity: attachMouse.pressed ? 0.65 : (attachMouse.containsMouse ? 0.95 : 0.45)
            source: Theme.glyphSource("hello-attach-symbolic")

            Behavior on opacity {
                NumberAnimation {
                    duration: Theme.hoverMs
                    easing.type: Easing.OutCubic
                }
            }

            MouseArea {
                id: attachMouse
                anchors.fill: parent
                anchors.margins: -Theme.spacing * 0.4
                hoverEnabled: true
                onClicked: Agent.pickFiles()
            }
        }

        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.showAgentTools
            width: Theme.glyphSize * 1.1
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            opacity: captureMouse.pressed ? 0.65 : (captureMouse.containsMouse ? 0.95 : 0.45)
            source: Theme.glyphSource("hello-screenshot-symbolic")

            Behavior on opacity {
                NumberAnimation {
                    duration: Theme.hoverMs
                    easing.type: Easing.OutCubic
                }
            }

            MouseArea {
                id: captureMouse
                anchors.fill: parent
                anchors.margins: -Theme.spacing * 0.4
                hoverEnabled: true
                onClicked: Agent.capture()
            }
        }

        Image {
            id: loupe
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.agentThinking
            width: Theme.glyphSize * 1.2
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            opacity: 0.45
            source: Theme.glyphSource("hello-search-symbolic")
        }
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
