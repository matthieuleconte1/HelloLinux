import QtQuick
import Hello
import Hello.Core

Item {
    id: root

    implicitHeight: Theme.rowHeight * 9

    Column {
        anchors.fill: parent

        // En-tête : commande et état (en cours / code de sortie + durée)
        Item {
            width: parent.width
            height: Theme.rowHeight

            Text {
                id: commandLabel
                anchors.left: parent.left
                anchors.leftMargin: Theme.rowHeight * 0.5
                anchors.right: statusLabel.left
                anchors.rightMargin: Theme.rowHeight * 0.3
                anchors.verticalCenter: parent.verticalCenter
                text: Output.command !== "" ? "$ " + Output.command : ""
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: Theme.bodyFontSize
                elide: Text.ElideMiddle
            }

            Text {
                id: statusLabel
                anchors.right: parent.right
                anchors.rightMargin: Theme.rowHeight * 0.5
                anchors.verticalCenter: parent.verticalCenter
                text: {
                    if (Output.running)
                        return "…  " + Output.elapsed
                    if (Output.finished)
                        return (Output.succeeded ? "✓" : "✗ code " + Output.exitStatus) + "  ·  " + Output.elapsed
                    return ""
                }
                color: Output.finished && Output.succeeded ? Theme.accent : Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.bodyFontSize
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.separator
        }

        // Corps défilant avec rendu ANSI en couleur
        Flickable {
            id: scroller
            width: parent.width
            height: Math.max(0, root.height - Theme.rowHeight * 2 - 2)
            contentWidth: width
            contentHeight: Math.max(height, outputArea.implicitHeight + Theme.rowHeight * 0.5)
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            function scrollToBottomIfNeeded() {
                const maxY = Math.max(0, contentHeight - height)
                if (contentY >= maxY - Theme.rowHeight)
                    contentY = maxY
            }

            TextEdit {
                id: outputArea
                width: scroller.width
                padding: Theme.rowHeight * 0.35
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.RichText
                color: Theme.text
                selectionColor: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: Theme.bodyFontSize
                text: (Output.isEmpty && !Output.running)
                    ? "<span style='color:" + Theme.textDim + "'>(aucune sortie)</span>"
                    : Output.richText
                onImplicitHeightChanged: scroller.scrollToBottomIfNeeded()
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.separator
        }

        // Pied de page : raccourcis (Copier, Arrêter/Relancer, Dans le terminal)
        Item {
            width: parent.width
            height: Theme.rowHeight

            Row {
                anchors.right: parent.right
                anchors.rightMargin: Theme.rowHeight * 0.4
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.rowHeight * 0.25

                Rectangle {
                    height: Theme.rowHeight * 0.68
                    width: copyHint.implicitWidth + Theme.rowHeight * 0.5
                    radius: Theme.radius * 0.4
                    color: copyMouse.pressed ? Theme.tileSelection : (copyMouse.containsMouse ? Theme.selection : Theme.surface)

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.hoverMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    Text {
                        id: copyHint
                        anchors.centerIn: parent
                        text: "Copier la sortie  ↵"
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                    }

                    MouseArea {
                        id: copyMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: Output.copyOutput()
                    }
                }

                Rectangle {
                    height: Theme.rowHeight * 0.68
                    width: stateHint.implicitWidth + Theme.rowHeight * 0.5
                    radius: Theme.radius * 0.4
                    color: stateMouse.pressed ? Theme.tileSelection : (stateMouse.containsMouse ? Theme.selection : Theme.surface)

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.hoverMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    Text {
                        id: stateHint
                        anchors.centerIn: parent
                        text: Output.running ? "Arrêter  Ctrl C" : "Relancer  Ctrl R"
                        color: Output.running ? Theme.accent : Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                    }

                    MouseArea {
                        id: stateMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: Output.running ? Output.cancel() : Output.rerun()
                    }
                }

                Rectangle {
                    height: Theme.rowHeight * 0.68
                    width: termHint.implicitWidth + Theme.rowHeight * 0.5
                    radius: Theme.radius * 0.4
                    color: termMouse.pressed ? Theme.tileSelection : (termMouse.containsMouse ? Theme.selection : Theme.surface)

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.hoverMs
                            easing.type: Easing.OutCubic
                        }
                    }

                    Text {
                        id: termHint
                        anchors.centerIn: parent
                        text: "Dans le terminal  Ctrl ↵"
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                    }

                    MouseArea {
                        id: termMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: Output.openInTerminal()
                    }
                }
            }
        }
    }

    Connections {
        target: Output
        function onChanged() {
            scroller.scrollToBottomIfNeeded()
        }
    }
}
