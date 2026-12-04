pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Section Recherche : classement, shell/terminal et commandes personnalisées.
Column {
    id: page

    property string expandedCommandId: ""

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.padding

    SettingsGroup {
        title: "Classement des résultats"

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "frecencyRanking"
            title: "Frécence"
            subtitle: "Les apps ouvertes souvent et récemment passent devant"
        }

        SettingsSwitchRow {
            settingKey: "learnQueries"
            title: "Apprendre ce que je tape"
            subtitle: "« f » finit par donner Firefox"
        }

        SettingsSwitchRow {
            settingKey: "showRecents"
            title: "Récents à l'ouverture"
            subtitle: "Avant même de taper"
        }

        SettingsButtonRow {
            showSeparator: true
            title: "Réinitialiser l'apprentissage"
            destructive: true
            onClicked: SettingsHost.resetUsage()
        }
    }

    SettingsGroup {
        title: "Terminal"

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "shellCommands"
            title: "Commandes shell"
            subtitle: "Dossiers, processus, ports (> commande, cd, kill, :3000…)"
            iconName: "hello-terminal-symbolic"
        }

        SettingsComboRow {
            settingKey: "terminal"
            title: "Application de terminal"
            options: SettingsHost.terminalChoices
        }

        SettingsComboRow {
            settingKey: "editor"
            title: "Éditeur de code"
            options: SettingsHost.editorChoices
        }

        SettingsSwitchRow {
            settingKey: "shellHistory"
            title: "Historique du shell"
            subtitle: "zsh et bash"
        }

        SettingsSwitchRow {
            settingKey: "useZoxide"
            title: "Dossiers fréquents de zoxide"
        }

        SettingsSwitchRow {
            settingKey: "shellInteractive"
            title: "Shell interactif"
            subtitle: "Alias et fonctions de ~/.zshrc"
        }

        SettingsButtonRow {
            showSeparator: true
            title: "Vider l'historique shell"
            destructive: true
            onClicked: SettingsHost.clearShellHistory()
        }
    }

    SettingsGroup {
        property string settingKey: "customCommands"

        title: "Commandes personnalisées"
        description: "Un mot-clé lance une commande ; « {} » est remplacé par ce qui suit (ex. « gh owner/repo »)."
        actionLabel: "Ajouter"
        onActionClicked: page.expandedCommandId = SettingsHost.addCustomCommand()

        Repeater {
            model: SettingsHost.customCommandsModel

            delegate: Column {
                id: cmdCard

                required property int index
                required property string cmdId
                required property string cmdName
                required property string cmdKeyword
                required property string cmdCommand
                required property string cmdMode
                readonly property bool expanded: page.expandedCommandId === cmdId

                width: parent ? parent.width : Theme.panelWidth

                Rectangle {
                    visible: cmdCard.index > 0
                    width: parent.width - Theme.padding * 1.5
                    x: Theme.padding * 0.75
                    height: Theme.strokeWidth
                    color: Theme.separator
                }

                Item {
                    width: parent.width
                    implicitHeight: Math.max(Theme.rowHeight * 1.15, cmdHeader.implicitHeight + Theme.spacing * 1.8)

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Theme.strokeWidth
                        radius: Theme.rowRadius
                        color: cmdMouse.containsMouse ? Theme.hover : "transparent"
                    }

                    RowLayout {
                        id: cmdHeader
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: Theme.padding * 0.75
                        anchors.rightMargin: Theme.padding * 0.75
                        spacing: Theme.spacing

                        Column {
                            Layout.fillWidth: true
                            spacing: Theme.spacing * 0.15

                            Text {
                                width: parent.width
                                text: cmdCard.cmdName !== "" ? cmdCard.cmdName : "Sans nom"
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.rowFontSize
                                elide: Text.ElideRight
                            }

                            Text {
                                width: parent.width
                                text: cmdCard.cmdCommand
                                color: Theme.textDim
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.smallFontSize
                                elide: Text.ElideRight
                            }
                        }

                        Text {
                            text: cmdCard.expanded ? "▴" : "▾"
                            color: Theme.textDim
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }

                        Rectangle {
                            Layout.preferredWidth: Theme.badgeSize + Theme.spacing * 0.6
                            Layout.preferredHeight: Layout.preferredWidth
                            radius: Theme.iconRadius
                            color: trashMouse.containsMouse ? Theme.selection : "transparent"

                            Image {
                                anchors.centerIn: parent
                                width: Theme.glyphSize * 0.9
                                height: width
                                sourceSize: Qt.size(width * 2, height * 2)
                                source: Theme.glyphSource("hello-trash-symbolic", SettingsHost.destructiveTint)
                            }

                            MouseArea {
                                id: trashMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: SettingsHost.removeCustomCommand(cmdCard.cmdId)
                            }
                        }
                    }

                    MouseArea {
                        id: cmdMouse
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.badgeSize + Theme.padding
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.expandedCommandId = cmdCard.expanded ? "" : cmdCard.cmdId
                    }
                }

                Column {
                    visible: cmdCard.expanded
                    width: parent.width
                    leftPadding: Theme.padding * 0.5
                    rightPadding: Theme.padding * 0.5
                    bottomPadding: Theme.spacing * 0.8

                    SettingsEntryRow {
                        width: parent.width - Theme.padding
                        title: "Nom"
                        customWrite: true
                        externalText: cmdCard.cmdName
                        onTextEdited: val => SettingsHost.updateCustomCommand(cmdCard.cmdId, "name", val)
                    }

                    SettingsEntryRow {
                        width: parent.width - Theme.padding
                        title: "Mot-clé"
                        customWrite: true
                        externalText: cmdCard.cmdKeyword
                        onTextEdited: val => SettingsHost.updateCustomCommand(cmdCard.cmdId, "keyword", val)
                    }

                    SettingsEntryRow {
                        width: parent.width - Theme.padding
                        title: "Commande"
                        customWrite: true
                        externalText: cmdCard.cmdCommand
                        onTextEdited: val => SettingsHost.updateCustomCommand(cmdCard.cmdId, "command", val)
                    }

                    SettingsComboRow {
                        width: parent.width - Theme.padding
                        title: "Exécution"
                        customWrite: true
                        externalValue: cmdCard.cmdMode
                        options: SettingsHost.customCommandModeChoices
                        onSelected: val => SettingsHost.updateCustomCommand(cmdCard.cmdId, "mode", val)
                    }
                }
            }
        }
    }
}
