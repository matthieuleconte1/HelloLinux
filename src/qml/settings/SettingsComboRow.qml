pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne à liste de choix (dépliable en place), liée dans les deux sens à une clé Settings.
Item {
    id: root

    property string settingKey: ""
    property var boundKeys: []
    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property var options: []
    property string externalValue: ""
    property bool customWrite: false
    property bool showSeparator: true
    property bool dropdownOpen: false

    signal selected(string value)

    readonly property string currentValue: (!root.customWrite && root.settingKey !== "")
        ? (SettingsHost.revision >= 0 ? String(SettingsHost.value(root.settingKey) ?? "") : "")
        : root.externalValue

    readonly property string currentLabel: {
        const list = root.options || []
        for (let i = 0; i < list.length; ++i) {
            if (String(list[i].value) === root.currentValue)
                return String(list[i].label)
        }
        return root.currentValue
    }

    function selectValue(val) {
        if (!root.enabled)
            return
        const str = String(val)
        root.dropdownOpen = false
        if (!root.customWrite && root.settingKey !== "")
            SettingsHost.setValue(root.settingKey, str)
        root.selected(str)
    }

    width: parent ? parent.width : Theme.panelWidth
    implicitHeight: mainColumn.implicitHeight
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

    Column {
        id: mainColumn
        width: parent.width

        Item {
            width: parent.width
            implicitHeight: Math.max(Theme.rowHeight * 1.15, headerLayout.implicitHeight + Theme.spacing * 1.8)

            Rectangle {
                anchors.fill: parent
                anchors.margins: Theme.strokeWidth
                radius: Theme.rowRadius
                color: headerMouse.containsMouse && root.enabled ? Theme.hover : "transparent"
            }

            RowLayout {
                id: headerLayout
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
                    Layout.preferredHeight: Theme.badgeSize + Theme.spacing * 0.8
                    Layout.preferredWidth: Math.min(Theme.panelWidth * 0.36, pillRow.implicitWidth + Theme.spacing * 1.8)
                    radius: Theme.iconRadius
                    color: Theme.badgeBackground
                    border.color: root.dropdownOpen ? Theme.accent : Theme.cardBorder
                    border.width: Theme.strokeWidth

                    RowLayout {
                        id: pillRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.spacing * 0.9
                        anchors.rightMargin: Theme.spacing * 0.9
                        spacing: Theme.spacing * 0.5

                        Text {
                            text: root.currentLabel
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: root.dropdownOpen ? "▴" : "▾"
                            color: Theme.textDim
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallFontSize
                        }
                    }
                }
            }

            MouseArea {
                id: headerMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: root.enabled
                cursorShape: Qt.PointingHandCursor
                onClicked: root.dropdownOpen = !root.dropdownOpen
            }
        }

        Column {
            visible: root.dropdownOpen
            width: parent.width
            leftPadding: Theme.padding * 0.75
            rightPadding: Theme.padding * 0.75
            bottomPadding: Theme.spacing * 0.9
            spacing: Theme.spacing * 0.3

            Repeater {
                model: root.options

                delegate: Rectangle {
                    id: optItem

                    required property var modelData
                    readonly property string optValue: String(modelData.value)
                    readonly property bool isSelected: optValue === root.currentValue

                    width: parent ? parent.width - Theme.padding * 1.5 : 0
                    implicitHeight: Math.max(Theme.rowHeight * 0.85, optCol.implicitHeight + Theme.spacing)
                    radius: Theme.iconRadius
                    color: isSelected ? Theme.selection : (optMouse.containsMouse ? Theme.hover : Theme.background)
                    border.color: isSelected ? Theme.accent : Theme.cardBorder
                    border.width: Theme.strokeWidth

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.spacing
                        anchors.rightMargin: Theme.spacing
                        spacing: Theme.spacing

                        Column {
                            id: optCol
                            Layout.fillWidth: true
                            spacing: Theme.spacing * 0.15

                            Text {
                                width: parent.width
                                text: String(optItem.modelData.label)
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.smallFontSize
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: Boolean(optItem.modelData.detail)
                                width: parent.width
                                text: optItem.modelData.detail ? String(optItem.modelData.detail) : ""
                                color: Theme.textDim
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.smallFontSize * 0.92
                                wrapMode: Text.Wrap
                            }
                        }

                        Image {
                            visible: optItem.isSelected
                            Layout.preferredWidth: Theme.glyphSize * 0.85
                            Layout.preferredHeight: Theme.glyphSize * 0.85
                            sourceSize: Qt.size(Theme.glyphSize * 2, Theme.glyphSize * 2)
                            source: Theme.glyphSource("hello-check-symbolic", Theme.accent)
                        }
                    }

                    MouseArea {
                        id: optMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectValue(optItem.optValue)
                    }
                }
            }
        }
    }
}
