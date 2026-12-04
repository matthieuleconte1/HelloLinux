pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne avec compteur numérique (− / valeur / +), liée dans les deux sens à une clé entière Settings.
Item {
    id: root

    property string settingKey: ""
    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property int minimum: 0
    property int maximum: 100
    property int stepSize: 1
    property bool showSeparator: true

    readonly property int currentValue: root.settingKey !== "" && SettingsHost.revision >= 0
        ? Math.round(Number(SettingsHost.value(root.settingKey)))
        : root.minimum

    function setNumericValue(val) {
        if (!root.enabled || root.settingKey === "")
            return
        const clamped = Math.max(root.minimum, Math.min(root.maximum, Math.round(Number(val))))
        SettingsHost.setValue(root.settingKey, clamped)
    }

    function stepUp() {
        setNumericValue(root.currentValue + root.stepSize)
    }

    function stepDown() {
        setNumericValue(root.currentValue - root.stepSize)
    }

    width: parent ? parent.width : Theme.panelWidth
    implicitHeight: Math.max(Theme.rowHeight * 1.15, layout.implicitHeight + Theme.spacing * 1.8)
    opacity: enabled ? 1.0 : 0.45

    Rectangle {
        visible: root.showSeparator
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: Theme.padding * 0.75
        anchors.rightMargin: Theme.padding * 0.75
        height: Theme.strokeWidth
        color: Theme.separator
    }

    RowLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.padding * 0.75
        anchors.rightMargin: Theme.padding * 0.75
        spacing: Theme.spacing * 1.1

        Image {
            visible: root.iconName !== ""
            Layout.preferredWidth: Theme.glyphSize
            Layout.preferredHeight: Theme.glyphSize
            sourceSize: Qt.size(Theme.glyphSize * 2, Theme.glyphSize * 2)
            source: Theme.glyphSource(root.iconName, Theme.textDim)
        }

        Column {
            Layout.fillWidth: true
            spacing: Theme.spacing * 0.2

            Text {
                width: parent.width
                text: root.title
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.rowFontSize
                wrapMode: Text.Wrap
            }

            Text {
                visible: root.subtitle !== ""
                width: parent.width
                text: root.subtitle
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                wrapMode: Text.Wrap
            }
        }

        Row {
            spacing: Theme.spacing * 0.4

            Rectangle {
                width: Theme.badgeSize + Theme.spacing * 0.6
                height: width
                radius: Theme.iconRadius
                color: minusMouse.containsMouse && root.currentValue > root.minimum ? Theme.selection : Theme.badgeBackground
                border.color: Theme.cardBorder
                border.width: Theme.strokeWidth
                opacity: root.currentValue > root.minimum ? 1.0 : 0.4

                Text {
                    anchors.centerIn: parent
                    text: "−"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.rowFontSize
                }

                MouseArea {
                    id: minusMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: root.enabled && root.currentValue > root.minimum
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepDown()
                }
            }

            Rectangle {
                width: Theme.iconSize * 2.4
                height: Theme.badgeSize + Theme.spacing * 0.6
                radius: Theme.iconRadius
                color: Theme.background
                border.color: Theme.cardBorder
                border.width: Theme.strokeWidth

                Text {
                    anchors.centerIn: parent
                    text: String(root.currentValue)
                    color: Theme.text
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.smallFontSize
                }
            }

            Rectangle {
                width: Theme.badgeSize + Theme.spacing * 0.6
                height: width
                radius: Theme.iconRadius
                color: plusMouse.containsMouse && root.currentValue < root.maximum ? Theme.selection : Theme.badgeBackground
                border.color: Theme.cardBorder
                border.width: Theme.strokeWidth
                opacity: root.currentValue < root.maximum ? 1.0 : 0.4

                Text {
                    anchors.centerIn: parent
                    text: "+"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.rowFontSize
                }

                MouseArea {
                    id: plusMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: root.enabled && root.currentValue < root.maximum
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepUp()
                }
            }
        }
    }
}
