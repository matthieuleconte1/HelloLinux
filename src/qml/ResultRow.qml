import QtQuick

Item {
    id: row

    required property int index
    required property string title
    required property var subtitle
    required property var accessory
    required property string iconKind
    required property string iconName
    required property string iconColor
    required property var checked

    signal clicked()

    readonly property bool current: ListView.isCurrentItem
    readonly property int iconSize: 26

    height: Theme.rowHeight

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        radius: Theme.radius / 2
        color: row.current ? Theme.selection : "transparent"
    }

    Item {
        id: icon
        x: 22
        anchors.verticalCenter: parent.verticalCenter
        width: row.iconSize
        height: row.iconSize

        Image {
            anchors.fill: parent
            visible: row.iconKind !== "text"
            sourceSize: Qt.size(width, height)
            asynchronous: row.iconKind === "image"
            fillMode: Image.PreserveAspectFit
            source: {
                const name = encodeURIComponent(row.iconName)
                if (row.iconKind === "text" || row.iconName === "")
                    return ""
                if (row.iconKind === "symbol")
                    return `image://hello/symbol/${encodeURIComponent(row.iconColor)}/${name}`
                return `image://hello/${row.iconKind}/${name}`
            }
        }

        Text {
            anchors.centerIn: parent
            visible: row.iconKind === "text"
            text: row.iconName
            color: Theme.text
            font.pixelSize: row.iconSize * 0.8
        }
    }

    Text {
        id: titleText
        anchors.left: icon.right
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, row.width - x - accessoryText.width - 48)
        text: row.title
        color: row.current ? Theme.selectionText : Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: 15 * Theme.textScale
        elide: Text.ElideRight
    }

    Text {
        anchors.left: titleText.right
        anchors.leftMargin: 8
        anchors.right: accessoryText.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: row.subtitle ?? ""
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: 14 * Theme.textScale
        elide: Text.ElideRight
    }

    Text {
        id: accessoryText
        anchors.right: parent.right
        anchors.rightMargin: 22
        anchors.verticalCenter: parent.verticalCenter
        text: row.checked === true ? "✓" : (row.accessory ?? "")
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: 13 * Theme.textScale
    }

    MouseArea {
        anchors.fill: parent
        onClicked: row.clicked()
    }
}
