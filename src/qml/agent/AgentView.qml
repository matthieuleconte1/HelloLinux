pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Vue d'une conversation avec l'agent IA : échanges précédents, demande en cours, étapes et réponse Markdown/LaTeX.
// Si l'utilisateur tape « / » dans le champ de question de suite, la liste des commandes remplace un instant la vue.
Item {
    id: view

    readonly property bool slashMode: Launcher.query.startsWith("/")
    readonly property int count: slashMode ? slashList.count : -1

    implicitHeight: slashMode
        ? slashList.implicitHeight
        : Math.max(flick.contentHeight, Theme.rowHeight * 3)

    function scrollToBottom() {
        flick.contentY = Math.max(0, flick.contentHeight - flick.height)
    }

    function followStream() {
        if (flick.contentY >= flick.contentHeight - flick.height - Theme.rowHeight * 1.5)
            Qt.callLater(view.scrollToBottom)
    }

    Component.onCompleted: {
        if (Agent.earlier.length > 0)
            Qt.callLater(view.scrollToBottom)
    }

    ResultList {
        id: slashList
        anchors.fill: parent
        visible: view.slashMode
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !view.slashMode
        clip: true
        contentWidth: width
        contentHeight: body.implicitHeight + Theme.padding * 2
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        Column {
            id: body
            x: Theme.padding
            y: Theme.padding
            width: Math.max(flick.width - Theme.padding * 2, 1)
            spacing: Theme.spacing * 1.2

            // Échanges précédents de la conversation.
            Repeater {
                model: Agent.earlier

                delegate: Column {
                    id: pastTurn

                    required property var modelData

                    width: body.width
                    spacing: Theme.spacing * 0.8

                    Row {
                        width: parent.width
                        spacing: Theme.spacing

                        Text {
                            width: Math.max(parent.width - pastLevel.implicitWidth - parent.spacing, 1)
                            text: pastTurn.modelData.request
                            color: Theme.text
                            font.family: Theme.serifFamily
                            font.pixelSize: Theme.rowFontSize * 1.1
                            wrapMode: Text.Wrap
                        }

                        Text {
                            id: pastLevel
                            text: pastTurn.modelData.levelTitle
                            color: pastTurn.modelData.levelTint !== "" ? pastTurn.modelData.levelTint : Theme.accent
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }
                    }

                    Text {
                        visible: pastTurn.modelData.code
                        width: parent.width
                        text: "Envoyé à une session de code dans le terminal"
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                        wrapMode: Text.Wrap
                    }

                    MarkdownView {
                        visible: !pastTurn.modelData.code && pastTurn.modelData.answer !== ""
                        width: parent.width
                        opacity: 0.82
                        text: pastTurn.modelData.answer
                        onLinkActivated: url => Agent.openLink(url)
                        onCopyRequested: copied => Agent.copyText(copied)
                    }

                    Rectangle {
                        width: parent.width
                        height: Theme.strokeWidth
                        color: Theme.separator
                    }
                }
            }

            // Demande en cours (affichée sous les échanges précédents ou une fois la réponse prête).
            Text {
                visible: Agent.showRequest && Agent.request !== ""
                width: body.width
                text: Agent.request
                color: Theme.text
                font.family: Theme.serifFamily
                font.pixelSize: Theme.fieldFontSize * 0.85
                wrapMode: Text.Wrap
            }

            // Niveau choisi et pièces jointes envoyées avec la demande.
            Flow {
                width: body.width
                spacing: Theme.spacing * 0.8
                visible: Agent.levelText !== "" || Agent.runAttachments.length > 0

                Row {
                    visible: Agent.levelText !== ""
                    height: Theme.badgeSize + Theme.spacing * 0.6
                    spacing: Theme.spacing * 0.5

                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Theme.glyphSize
                        height: width
                        sourceSize: Qt.size(width * 2, height * 2)
                        source: Theme.glyphSource(Agent.levelIcon, Agent.levelTint)
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Agent.levelText
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                    }
                }

                Repeater {
                    model: Agent.runAttachments

                    delegate: Attachment {
                        required property var modelData
                        path: modelData.path
                        name: modelData.name
                        image: modelData.image
                        removable: false
                    }
                }
            }

            // État en cours (réflexion, réponse, fait, délégué, échec).
            Row {
                width: body.width
                spacing: Theme.spacing * 0.7
                visible: Agent.statusText !== ""

                Image {
                    id: statusIcon
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.glyphSize
                    height: width
                    sourceSize: Qt.size(width * 2, height * 2)
                    source: Theme.glyphSource(Agent.statusIcon, Agent.statusTint)

                    RotationAnimator on rotation {
                        from: 0
                        to: 360
                        duration: Math.max(Theme.animationMs * 6, 1)
                        loops: Animation.Infinite
                        running: Agent.thinking && Theme.animations
                        onRunningChanged: {
                            if (!running)
                                statusIcon.rotation = 0
                        }
                    }
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(parent.width - statusIcon.width - parent.spacing, 1)
                    text: Agent.statusText
                    color: Agent.statusTint !== "" ? Agent.statusTint : Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.rowFontSize
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
            }

            // Étapes menées par l'IA (commandes, lectures, recherches).
            Column {
                width: body.width
                spacing: Theme.spacing * 0.4
                visible: Agent.steps.length > 0

                Text {
                    visible: Agent.hiddenSteps !== ""
                    width: parent.width
                    text: Agent.hiddenSteps
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallFontSize
                }

                Repeater {
                    model: Agent.steps

                    delegate: Row {
                        id: stepRow

                        required property int index
                        required property string modelData

                        readonly property bool isCurrent: Agent.thinking && index === Agent.steps.length - 1
                        readonly property bool isCommand: modelData.startsWith("$ ")

                        width: body.width
                        spacing: Theme.spacing * 0.6

                        Text {
                            id: stepMark
                            text: stepRow.isCurrent ? "◌" : "✓"
                            color: stepRow.isCurrent ? Theme.accent : Theme.textDim
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }

                        Text {
                            width: Math.max(parent.width - stepMark.implicitWidth - parent.spacing, 1)
                            text: stepRow.modelData
                            color: stepRow.isCurrent ? Theme.text : Theme.textDim
                            font.family: stepRow.isCommand ? Theme.fontMono : Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                            elide: Text.ElideMiddle
                        }
                    }
                }
            }

            // Réponse rendue en Markdown et LaTeX (composant de la tâche 7).
            MarkdownView {
                visible: Agent.text !== ""
                width: body.width
                text: Agent.text
                plain: Agent.plainText
                monospace: Agent.monospaceText
                onLinkActivated: url => Agent.openLink(url)
                onCopyRequested: copied => Agent.copyText(copied)
            }

            // Détails d'une action terminée (« DONE: … »).
            Text {
                visible: Agent.details !== ""
                width: body.width
                text: Agent.details
                color: Theme.textDim
                font.family: Theme.fontMono
                font.pixelSize: Theme.smallFontSize
                wrapMode: Text.Wrap
            }

            // Temps écoulé pendant la réflexion.
            Text {
                visible: Agent.elapsed !== ""
                text: Agent.elapsed
                color: Theme.textDim
                font.family: Theme.fontMono
                font.pixelSize: Theme.smallFontSize
            }
        }
    }

    Connections {
        target: Agent
        function onRunChanged() {
            view.followStream()
        }
    }
}
