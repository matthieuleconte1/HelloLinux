pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Ligne-bouton centrée (normale ou destructive).
Item {
    id: root

    property string title: ""
    property bool destructive: false
    property bool showSeparator: false

    signal clicked()

    width: parent ? parent.width : Theme.panelWidth
    implicitHeight: Theme.rowHeight * 1.1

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

    Rectangle {
        anchors.fill: parent
        anchors.margins: Theme.strokeWidth
        radius: Theme.rowRadius
        color: mouse.pressed ? Theme.selection : (mouse.containsMouse ? Theme.hover : "transparent")

        Behavior on color {
            ColorAnimation {
                duration: Theme.hoverMs
                easing.type: Easing.OutCubic
            }
        }
    }

    Text {
        anchors.centerIn: parent
        text: root.title
        color: root.destructive ? SettingsHost.destructiveTint : Theme.accent
        font.family: Theme.fontFamily
        font.pixelSize: Theme.rowFontSize
        font.weight: Font.Medium
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
