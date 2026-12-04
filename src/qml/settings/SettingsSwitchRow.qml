pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne avec interrupteur, liée dans les deux sens à une clé Settings (ou à un booléen externe).
Item {
    id: root

    property string settingKey: ""
    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property bool externalChecked: false
    property bool showSeparator: true

    signal toggled(bool checked)

    readonly property bool checked: root.settingKey !== ""
        ? (SettingsHost.revision >= 0 && Boolean(SettingsHost.value(root.settingKey)))
        : root.externalChecked

    function toggle() {
        if (!root.enabled)
            return
        const next = !root.checked
        if (root.settingKey !== "")
            SettingsHost.setValue(root.settingKey, next)
        root.toggled(next)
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

    Rectangle {
        anchors.fill: parent
        anchors.margins: Theme.strokeWidth
        radius: Theme.rowRadius
        color: rowMouse.pressed && root.enabled ? Theme.selection
            : (rowMouse.containsMouse && root.enabled ? Theme.hover : "transparent")

        Behavior on color {
            ColorAnimation {
                duration: Theme.hoverMs
                easing.type: Easing.OutCubic
            }
        }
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

        Rectangle {
            id: track
            Layout.preferredWidth: Theme.badgeSize * 1.9
            Layout.preferredHeight: Theme.badgeSize * 1.05
            radius: height / 2
            color: root.checked ? Theme.accent : Theme.tileBackground
            border.color: root.checked ? Theme.accent : Theme.cardBorder
            border.width: Theme.strokeWidth

            Behavior on color {
                ColorAnimation {
                    duration: Theme.animationMs
                    easing.type: Easing.OutCubic
                }
            }

            Rectangle {
                id: knob
                width: track.height - Theme.spacing * 0.5
                height: width
                radius: height / 2
                y: (track.height - height) / 2
                x: root.checked ? track.width - width - Theme.spacing * 0.25 : Theme.spacing * 0.25
                color: root.checked ? Theme.background : Theme.text

                Behavior on x {
                    NumberAnimation {
                        duration: Theme.animationMs
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: root.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggle()
    }
}
