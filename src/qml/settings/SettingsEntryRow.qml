pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne de saisie de texte, liée dans les deux sens à une clé chaîne Settings (ou à un texte externe).
Item {
    id: root

    property string settingKey: ""
    property string title: ""
    property string placeholderText: ""
    property string externalText: ""
    property bool customWrite: false
    property bool showSeparator: true

    signal textEdited(string value)

    readonly property string currentText: (!root.customWrite && root.settingKey !== "")
        ? (SettingsHost.revision >= 0 ? String(SettingsHost.value(root.settingKey) ?? "") : "")
        : root.externalText

    function setTextValue(val) {
        if (!root.enabled)
            return
        const str = String(val)
        if (input.text !== str)
            input.text = str
        if (!root.customWrite && root.settingKey !== "")
            SettingsHost.setValue(root.settingKey, str)
        root.textEdited(str)
    }

    onCurrentTextChanged: {
        if (input.text !== root.currentText)
            input.text = root.currentText
    }

    Component.onCompleted: input.text = root.currentText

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

        Text {
            text: root.title
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.rowFontSize
            Layout.preferredWidth: Theme.panelWidth * 0.24
            elide: Text.ElideRight
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.badgeSize + Theme.spacing * 0.9
            radius: Theme.iconRadius
            color: Theme.background
            border.color: input.activeFocus ? Theme.accent : Theme.cardBorder
            border.width: Theme.strokeWidth

            TextInput {
                id: input
                anchors.fill: parent
                anchors.leftMargin: Theme.spacing * 0.9
                anchors.rightMargin: Theme.spacing * 0.9
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.background
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
                clip: true
                enabled: root.enabled
                onTextEdited: root.setTextValue(text)
            }

            Text {
                visible: input.text === "" && root.placeholderText !== ""
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: Theme.spacing * 0.9
                text: root.placeholderText
                color: Theme.placeholder
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallFontSize
            }
        }
    }
}
