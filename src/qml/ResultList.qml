import QtQuick
import Hello.Core

ListView {
    id: list

    implicitHeight: contentHeight + topMargin + bottomMargin
    model: Launcher.items
    currentIndex: Launcher.selected
    clip: true
    interactive: contentHeight > height
    boundsBehavior: Flickable.StopAtBounds
    highlightMoveDuration: 0
    topMargin: 6
    bottomMargin: 6

    onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

    section.property: "section"
    section.delegate: Text {
        required property string section
        width: ListView.view.width
        height: section !== "" ? 28 : 0
        leftPadding: 22
        verticalAlignment: Text.AlignBottom
        bottomPadding: 4
        text: section
        color: Theme.textDim
        font.family: Theme.fontFamily
        font.pixelSize: 12 * Theme.textScale
    }

    delegate: ResultRow {
        width: ListView.view.width
        onClicked: {
            Launcher.selected = index
            Launcher.activate("primary")
        }
    }
}
