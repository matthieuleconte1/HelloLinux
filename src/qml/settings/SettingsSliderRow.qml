pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Hello
import Hello.Core

// Ligne avec curseur et repères nommés, liée dans les deux sens à une clé numérique Settings.
Item {
    id: root

    property string settingKey: ""
    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property real minimum: 0
    property real maximum: 1
    property int decimals: 2
    property string unitSuffix: ""
    property var marks: []
    property bool showSeparator: true

    readonly property real currentValue: root.settingKey !== "" && SettingsHost.revision >= 0
        ? Number(SettingsHost.value(root.settingKey))
        : root.minimum

    readonly property real fraction: root.maximum > root.minimum
        ? Math.max(0, Math.min(1, (root.currentValue - root.minimum) / (root.maximum - root.minimum)))
        : 0

    function setNumericValue(val) {
        if (!root.enabled || root.settingKey === "")
            return
        const clamped = Math.max(root.minimum, Math.min(root.maximum, Number(val)))
        const factor = Math.pow(10, root.decimals)
        const rounded = Math.round(clamped * factor) / factor
        SettingsHost.setValue(root.settingKey, rounded)
    }

    function formattedValue() {
        const s = root.decimals > 0 ? root.currentValue.toFixed(root.decimals) : String(Math.round(root.currentValue))
        return root.unitSuffix !== "" ? `${s} ${root.unitSuffix}` : s
    }

    width: parent ? parent.width : Theme.panelWidth
    implicitHeight: Math.max(Theme.rowHeight * 1.4, layout.implicitHeight + Theme.spacing * 2)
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

        Column {
            Layout.preferredWidth: Theme.panelWidth * 0.32
            spacing: Theme.spacing * 0.4

            Item {
                id: sliderArea
                width: parent.width
                height: Theme.badgeSize

                Rectangle {
                    id: rail
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: Theme.strokeWidth * 4
                    radius: height / 2
                    color: Theme.tileBackground

                    Rectangle {
                        width: parent.width * root.fraction
                        height: parent.height
                        radius: parent.radius
                        color: Theme.accent
                    }
                }

                Rectangle {
                    id: handle
                    width: Theme.glyphSize * 0.9
                    height: width
                    radius: height / 2
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(0, Math.min(parent.width - width, root.fraction * (parent.width - width)))
                    color: Theme.text
                    border.color: Theme.accent
                    border.width: Theme.strokeWidth * 2
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: root.enabled
                    cursorShape: Qt.PointingHandCursor
                    function updateFromX(mx) {
                        const usable = Math.max(1, sliderArea.width - handle.width)
                        const f = Math.max(0, Math.min(1, (mx - handle.width / 2) / usable))
                        root.setNumericValue(root.minimum + f * (root.maximum - root.minimum))
                    }
                    onPressed: mouse => updateFromX(mouse.x)
                    onPositionChanged: mouse => {
                        if (pressed)
                            updateFromX(mouse.x)
                    }
                }
            }

            RowLayout {
                width: parent.width
                visible: root.marks.length > 0

                Repeater {
                    model: root.marks

                    delegate: Text {
                        id: markText

                        required property int index
                        required property var modelData

                        text: String(modelData.label)
                        color: Math.abs(root.currentValue - Number(modelData.value)) < 0.01 ? Theme.accent : Theme.textDim
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallFontSize * 0.9
                        horizontalAlignment: index === 0
                            ? Text.AlignLeft
                            : (index === root.marks.length - 1 ? Text.AlignRight : Text.AlignHCenter)
                        Layout.fillWidth: true

                        MouseArea {
                            anchors.fill: parent
                            enabled: root.enabled
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.setNumericValue(Number(markText.modelData.value))
                        }
                    }
                }
            }
        }

        Text {
            Layout.preferredWidth: Theme.iconSize * 1.9
            horizontalAlignment: Text.AlignRight
            text: root.formattedValue()
            color: Theme.textDim
            font.family: Theme.fontMono
            font.pixelSize: Theme.smallFontSize
        }
    }
}
