pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Hello
import Hello.Core

// Fenêtre autonome des réglages (Ctrl ,), instanciée par SettingsHost via QQmlComponent.
Window {
    id: settingsWindow

    title: "Réglages de Hello"
    width: Math.round(Theme.panelWidth * 1.28)
    height: Math.round(Theme.panelHeight * 1.56)
    minimumWidth: Math.round(Theme.panelWidth * 0.92)
    minimumHeight: Theme.panelHeight
    color: Theme.background

    function sectionSource(id) {
        switch (id) {
        case "appearance":
            return Qt.resolvedUrl("AppearancePage.qml")
        case "search":
            return Qt.resolvedUrl("SearchPage.qml")
        case "clipboard":
            return Qt.resolvedUrl("ClipboardPage.qml")
        case "agent":
            return Qt.resolvedUrl("AgentPage.qml")
        default:
            return Qt.resolvedUrl("GeneralPage.qml")
        }
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape || (event.key === Qt.Key_W && (event.modifiers & Qt.ControlModifier))) {
                SettingsHost.close()
                event.accepted = true
            }
        }

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Barre latérale de navigation.
            Rectangle {
                Layout.preferredWidth: Math.round(Theme.panelWidth * 0.28)
                Layout.fillHeight: true
                color: Theme.background

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.padding * 0.75
                    spacing: Theme.spacing * 0.6

                    Text {
                        text: "Réglages"
                        color: Theme.text
                        font.family: Theme.serifFamily
                        font.pixelSize: Theme.tileFontSize * 1.25
                        Layout.leftMargin: Theme.spacing * 0.8
                        Layout.topMargin: Theme.spacing * 0.4
                        Layout.bottomMargin: Theme.spacing * 0.6
                    }

                    Repeater {
                        model: SettingsHost.sections

                        delegate: Rectangle {
                            id: navItem

                            required property var modelData
                            readonly property string secId: String(modelData.id)
                            readonly property bool active: SettingsHost.currentSection === secId

                            Layout.fillWidth: true
                            Layout.preferredHeight: Theme.rowHeight * 0.95
                            radius: Theme.rowRadius
                            color: active ? Theme.selection : (navMouse.containsMouse ? Theme.hover : "transparent")

                            Rectangle {
                                visible: navItem.active
                                width: Theme.strokeWidth * 3
                                height: parent.height * 0.52
                                radius: width / 2
                                anchors.left: parent.left
                                anchors.leftMargin: Theme.spacing * 0.35
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.accent
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.spacing * 1.1
                                anchors.rightMargin: Theme.spacing
                                spacing: Theme.spacing

                                Image {
                                    Layout.preferredWidth: Theme.glyphSize
                                    Layout.preferredHeight: Theme.glyphSize
                                    sourceSize: Qt.size(Theme.glyphSize * 2, Theme.glyphSize * 2)
                                    source: Theme.glyphSource(String(navItem.modelData.icon),
                                        navItem.active ? Theme.accent : Theme.textDim)
                                }

                                Text {
                                    text: String(navItem.modelData.title)
                                    color: navItem.active ? Theme.text : Theme.textDim
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.rowFontSize
                                    font.weight: navItem.active ? Font.Medium : Font.Normal
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            MouseArea {
                                id: navMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: SettingsHost.currentSection = navItem.secId
                            }
                        }
                    }

                    Item {
                        Layout.fillHeight: true
                    }

                    Text {
                        text: `Hello ${SettingsHost.version}`
                        color: Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize
                        Layout.leftMargin: Theme.spacing * 0.8
                        Layout.bottomMargin: Theme.spacing * 0.3
                    }
                }
            }

            // Séparateur vertical.
            Rectangle {
                Layout.preferredWidth: Theme.strokeWidth
                Layout.fillHeight: true
                color: Theme.separator
            }

            // Contenu de la section active.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.fieldHeight * 0.88

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: Theme.padding * 1.4
                        anchors.verticalCenter: parent.verticalCenter
                        text: SettingsHost.currentSectionTitle
                        color: Theme.text
                        font.family: Theme.serifFamily
                        font.pixelSize: Theme.fieldFontSize * 0.85
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: Theme.strokeWidth
                        color: Theme.separator
                    }
                }

                Flickable {
                    id: scroller
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: pageLoader.implicitHeight + Theme.padding * 2.5
                    boundsBehavior: Flickable.StopAtBounds

                    Loader {
                        id: pageLoader
                        objectName: "settingsPageLoader"
                        x: Theme.padding * 1.4
                        y: Theme.padding * 1.1
                        width: Math.max(scroller.width - Theme.padding * 2.8, Theme.panelWidth * 0.5)
                        source: settingsWindow.sectionSource(SettingsHost.currentSection)
                        onLoaded: scroller.contentY = 0
                    }
                }
            }
        }
    }
}
