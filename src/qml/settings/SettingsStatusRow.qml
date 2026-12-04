pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne d'état (icône ok/avertissement, titre, détail et boutons d'action optionnels).
Item {
    id: root

    property string title: ""
    property string detail: ""
    property bool ok: false
    property string iconName: ""
    property string iconTint: ""
    property string actionLabel: ""
    property bool actionEnabled: true
    property bool actionSuggested: false
    property string secondaryLabel: ""
    property bool showSeparator: true

    signal actionClicked()
    signal secondaryClicked()

    readonly property string resolvedIcon: root.iconName !== ""
        ? root.iconName
        : (root.ok ? "hello-ok-symbolic" : "hello-warning-symbolic")

    readonly property string resolvedTint: root.iconTint !== ""
        ? root.iconTint
        : (root.ok ? SettingsHost.successTint : SettingsHost.warningTint)

    width: parent ? parent.width : Theme.panelWidth
    implicitHeight: Math.max(Theme.rowHeight * 1.15, layout.implicitHeight + Theme.spacing * 1.8)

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
            Layout.preferredWidth: Theme.glyphSize
            Layout.preferredHeight: Theme.glyphSize
            sourceSize: Qt.size(Theme.glyphSize * 2, Theme.glyphSize * 2)
            source: Theme.glyphSource(root.resolvedIcon, root.resolvedTint)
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
                visible: root.detail !== ""
                width: parent.width
                text: root.detail
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                wrapMode: Text.Wrap
            }
        }

        Rectangle {
            visible: root.secondaryLabel !== ""
            Layout.preferredWidth: secText.implicitWidth + Theme.spacing * 1.8
            Layout.preferredHeight: Theme.badgeSize + Theme.spacing * 0.7
            radius: Theme.iconRadius
            color: secMouse.containsMouse ? Theme.hover : "transparent"

            Text {
                id: secText
                anchors.centerIn: parent
                text: root.secondaryLabel
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
            }

            MouseArea {
                id: secMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.secondaryClicked()
            }
        }

        Rectangle {
            visible: root.actionLabel !== ""
            Layout.preferredWidth: actText.implicitWidth + Theme.spacing * 2
            Layout.preferredHeight: Theme.badgeSize + Theme.spacing * 0.7
            radius: Theme.iconRadius
            color: root.actionSuggested
                ? Theme.accent
                : (actMouse.containsMouse && root.actionEnabled ? Theme.selection : Theme.badgeBackground)
            border.color: root.actionSuggested ? Theme.accent : Theme.cardBorder
            border.width: Theme.strokeWidth
            opacity: root.actionEnabled ? 1.0 : 0.45

            Text {
                id: actText
                anchors.centerIn: parent
                text: root.actionLabel
                color: root.actionSuggested ? Theme.background : Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                font.weight: root.actionSuggested ? Font.DemiBold : Font.Normal
            }

            MouseArea {
                id: actMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: root.actionEnabled
                cursorShape: Qt.PointingHandCursor
                onClicked: root.actionClicked()
            }
        }
    }
}
