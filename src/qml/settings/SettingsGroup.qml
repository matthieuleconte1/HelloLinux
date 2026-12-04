pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello

// Groupe de réglages : en-tête optionnel (titre, action à droite), description et carte arrondie.
Column {
    id: root

    property string title: ""
    property string description: ""
    property string actionLabel: ""
    property bool actionEnabled: true
    default property alias content: body.data

    signal actionClicked()

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.spacing * 0.7

    RowLayout {
        width: parent.width
        visible: root.title !== "" || root.actionLabel !== ""
        spacing: Theme.spacing

        Text {
            visible: root.title !== ""
            text: root.title
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        Item {
            visible: root.title === ""
            Layout.fillWidth: true
        }

        Rectangle {
            visible: root.actionLabel !== ""
            implicitWidth: actionText.implicitWidth + Theme.spacing * 1.8
            implicitHeight: Theme.badgeSize + Theme.spacing * 0.6
            radius: Theme.iconRadius
            color: actionMouse.containsMouse && root.actionEnabled ? Theme.selection : Theme.badgeBackground
            border.color: Theme.cardBorder
            border.width: Theme.strokeWidth
            opacity: root.actionEnabled ? 1.0 : 0.45

            Text {
                id: actionText
                anchors.centerIn: parent
                text: root.actionLabel
                color: Theme.accent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                font.weight: Font.Medium
            }

            MouseArea {
                id: actionMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: root.actionEnabled
                cursorShape: Qt.PointingHandCursor
                onClicked: root.actionClicked()
            }
        }
    }

    Text {
        visible: root.description !== ""
        width: parent.width
        text: root.description
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallFontSize
        wrapMode: Text.Wrap
    }

    Rectangle {
        width: parent.width
        implicitHeight: body.implicitHeight
        radius: Theme.tileRadius
        color: Theme.surface
        border.color: Theme.cardBorder
        border.width: Theme.strokeWidth

        Column {
            id: body
            width: parent.width
        }
    }
}
