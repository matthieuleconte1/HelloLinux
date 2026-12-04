pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Section IA : activation, stratégie, configuration des trois niveaux, fournisseurs et conversations.
Column {
    id: page

    property int expandedLevel: 0

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.padding

    SettingsGroup {
        title: "Assistant"
        description: "Tape « ? » puis ta demande ; « ?? » force Recherche & Action, « ??? » Code. Ctrl O joint un fichier, Ctrl ⇧ S une capture d'écran, Ctrl W masque Hello pendant que l'IA travaille."

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "agentEnabled"
            title: "Proposer l'IA dans les résultats"
            iconName: "hello-sparkle-symbolic"
        }

        SettingsComboRow {
            settingKey: "agentStrategy"
            title: "Niveau"
            options: SettingsHost.agentStrategyChoices
        }
    }

    SettingsGroup {
        title: "Les trois niveaux"
        description: "Chaque niveau a son fournisseur et son modèle."

        Repeater {
            model: SettingsHost.agentLevels

            delegate: Column {
                id: levelCard

                required property int index
                required property var modelData
                readonly property int levelNum: Number(modelData.level)
                readonly property bool expanded: page.expandedLevel === levelNum

                width: parent ? parent.width : Theme.panelWidth

                Rectangle {
                    visible: levelCard.index > 0
                    width: parent.width - Theme.padding * 1.5
                    x: Theme.padding * 0.75
                    height: Theme.strokeWidth
                    color: Theme.separator
                }

                Item {
                    width: parent.width
                    implicitHeight: Math.max(Theme.rowHeight * 1.2, levelHeader.implicitHeight + Theme.spacing * 1.8)

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: Theme.strokeWidth
                        radius: Theme.rowRadius
                        color: levelMouse.containsMouse ? Theme.hover : "transparent"
                    }

                    RowLayout {
                        id: levelHeader
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: Theme.padding * 0.75
                        anchors.rightMargin: Theme.padding * 0.75
                        spacing: Theme.spacing * 1.1

                        Image {
                            Layout.preferredWidth: Theme.glyphSize
                            Layout.preferredHeight: Theme.glyphSize
                            sourceSize: Qt.size(Theme.glyphSize * 2, Theme.glyphSize * 2)
                            source: Theme.glyphSource(String(levelCard.modelData.icon), String(levelCard.modelData.tint))
                        }

                        Column {
                            Layout.fillWidth: true
                            spacing: Theme.spacing * 0.2

                            Text {
                                width: parent.width
                                text: String(levelCard.modelData.title)
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.rowFontSize
                                wrapMode: Text.Wrap
                            }

                            Text {
                                width: parent.width
                                text: String(levelCard.modelData.subtitle)
                                color: Theme.textDim
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.smallFontSize
                                wrapMode: Text.Wrap
                            }
                        }

                        Text {
                            text: levelCard.expanded ? "▴" : "▾"
                            color: Theme.textDim
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }
                    }

                    MouseArea {
                        id: levelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.expandedLevel = levelCard.expanded ? 0 : levelCard.levelNum
                    }
                }

                Column {
                    visible: levelCard.expanded
                    width: parent.width
                    leftPadding: Theme.padding * 0.5
                    rightPadding: Theme.padding * 0.5
                    bottomPadding: Theme.spacing * 0.8

                    SettingsComboRow {
                        width: parent.width - Theme.padding
                        settingKey: String(levelCard.modelData.engineKey)
                        customWrite: true
                        title: "Fournisseur"
                        externalValue: String(levelCard.modelData.engine)
                        options: levelCard.modelData.engineChoices
                        onSelected: val => SettingsHost.setAgentLevelEngine(levelCard.levelNum, val)
                    }

                    SettingsComboRow {
                        width: parent.width - Theme.padding
                        boundKeys: [String(levelCard.modelData.providerKey), String(levelCard.modelData.modelKey)]
                        customWrite: true
                        title: "Modèle"
                        externalValue: String(levelCard.modelData.modelValue)
                        options: levelCard.modelData.modelChoices
                        onSelected: val => SettingsHost.setAgentLevelModel(levelCard.levelNum, val)
                    }

                    SettingsComboRow {
                        width: parent.width - Theme.padding
                        settingKey: String(levelCard.modelData.reasoningKey)
                        customWrite: true
                        title: "Raisonnement"
                        subtitle: "Plus élevé : plus réfléchi, mais plus lent"
                        externalValue: String(levelCard.modelData.reasoningValue)
                        options: levelCard.modelData.reasoningChoices
                        onSelected: val => SettingsHost.setAgentLevelReasoning(levelCard.levelNum, val)
                    }

                    SettingsEntryRow {
                        visible: Boolean(levelCard.modelData.showWorkdir)
                        width: parent.width - Theme.padding
                        settingKey: Boolean(levelCard.modelData.showWorkdir) ? "agentWorkdir" : ""
                        title: "Dossier de travail"
                        placeholderText: "~"
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: "Fournisseurs"
        actionLabel: "Revérifier"
        onActionClicked: SettingsHost.recheckEngines()

        Repeater {
            model: SettingsHost.agentEngines

            delegate: SettingsStatusRow {
                id: engRow

                required property int index
                required property var modelData

                showSeparator: index > 0
                title: String(modelData.title)
                ok: Boolean(modelData.installed)
                detail: String(modelData.detail)
                actionLabel: Boolean(modelData.installed) ? "" : "Installer…"
                onActionClicked: SettingsHost.installEngine(String(engRow.modelData.id))
            }
        }
    }

    SettingsGroup {
        title: "Conversations"
        description: "Sous une réponse, une question de suite reçoit les échanges précédents."

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "agentHistory"
            title: "Garder les conversations"
            subtitle: "Pour les reprendre avec « /resume »"
            iconName: "hello-chats-symbolic"
        }

        SettingsButtonRow {
            visible: SettingsHost.chatCount > 0
            showSeparator: true
            destructive: true
            title: `Effacer les ${SettingsHost.chatCount} conversations`
            onClicked: SettingsHost.clearChats()
        }
    }
}
