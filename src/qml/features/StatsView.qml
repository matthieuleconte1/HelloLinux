import QtQuick
import Hello
import Hello.Core

Item {
    id: root

    implicitHeight: Theme.rowHeight * 9

    readonly property int listWidth: Math.round(width * 0.46)

    ResultList {
        id: listPane
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: root.listWidth
    }

    Rectangle {
        id: divider
        anchors.left: listPane.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: Theme.separator
    }

    Item {
        id: detailPane
        anchors.left: divider.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        Column {
            anchors.fill: parent
            anchors.margins: Theme.rowHeight * 0.45
            spacing: Theme.rowHeight * 0.3
            visible: Stats.hasSelection

            Text {
                width: parent.width
                text: Stats.title
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 17 * Theme.textScale
                font.bold: true
                elide: Text.ElideRight
            }

            // Histogramme des 14 derniers jours
            Item {
                id: chartBox
                width: parent.width
                height: Theme.rowHeight * 2.1

                readonly property int peak: {
                    let m = 1
                    const arr = Stats.daily
                    for (let i = 0; i < arr.length; ++i) {
                        if (arr[i] > m)
                            m = arr[i]
                    }
                    return m
                }

                Row {
                    anchors.fill: parent
                    spacing: 4

                    Repeater {
                        model: Stats.daily

                        Item {
                            required property var modelData
                            width: Math.max(4, (chartBox.width - 4 * Math.max(0, Stats.daily.length - 1))
                                / Math.max(1, Stats.daily.length))
                            height: chartBox.height

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                readonly property int countValue: Number(modelData)
                                height: countValue > 0
                                    ? Math.max(3, (chartBox.height - 4) * countValue / chartBox.peak)
                                    : 2
                                radius: Math.min(Theme.radius * 0.15, width * 0.4)
                                color: Theme.accent
                                opacity: countValue > 0 ? 1.0 : 0.25
                            }
                        }
                    }
                }
            }

            Text {
                width: parent.width
                text: "14 derniers jours"
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: 12 * Theme.textScale
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.separator
            }

            Grid {
                width: parent.width
                columns: 2
                columnSpacing: Theme.rowHeight * 0.4
                rowSpacing: Theme.rowHeight * 0.16

                Text {
                    text: "Total"
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }
                Text {
                    text: String(Stats.total)
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }

                Text {
                    text: "7 jours"
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }
                Text {
                    text: String(Stats.week)
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }

                Text {
                    text: "30 jours"
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }
                Text {
                    text: String(Stats.month)
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }

                Text {
                    text: "Appris"
                    color: Theme.textDim
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                }
                Text {
                    width: Math.max(0, detailPane.width - Theme.rowHeight * 3)
                    text: Stats.shortcutsText
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Theme.textScale
                    elide: Text.ElideRight
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: !Stats.hasSelection
            text: "Aucune statistique d'utilisation"
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: 14 * Theme.textScale
        }
    }
}
