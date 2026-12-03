import QtQuick
import Hello.Core

Rectangle {
    id: panel

    signal closeRequested()

    readonly property int fieldHeight: 60
    readonly property int maxListHeight: Theme.rowHeight * 9

    implicitHeight: content.implicitHeight
    color: Theme.background
    radius: Theme.radius
    border.color: Theme.separator
    border.width: 1

    function handleKey(event) {
        const ctrl = event.modifiers & Qt.ControlModifier
        const alt = event.modifiers & Qt.AltModifier
        const shift = event.modifiers & Qt.ShiftModifier
        switch (event.key) {
        case Qt.Key_Up:
            Launcher.move(-1)
            break
        case Qt.Key_Down:
            Launcher.move(1)
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            Launcher.activate(ctrl ? "secondary" : alt ? "tertiary" : shift ? "copy" : "primary")
            break
        case Qt.Key_Escape:
            if (!Launcher.back())
                panel.closeRequested()
            break
        case Qt.Key_Tab:
        case Qt.Key_Backtab:
            Launcher.complete()
            break
        case Qt.Key_Delete:
            if (!shift)
                return
            Launcher.activate("remove")
            break
        case Qt.Key_Backspace:
            if (field.text !== "" || Launcher.mode === "root")
                return
            Launcher.back()
            break
        case Qt.Key_W:
            if (!ctrl)
                return
            panel.closeRequested()
            break
        default:
            return
        }
        event.accepted = true
    }

    Column {
        id: content
        width: parent.width

        Item {
            width: parent.width
            height: panel.fieldHeight

            TextInput {
                id: field
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 22
                verticalAlignment: TextInput.AlignVCenter
                focus: true
                color: Theme.text
                selectionColor: Theme.accent
                font.family: Theme.fontFamily
                font.pixelSize: 22 * Theme.textScale
                clip: true
                Keys.onPressed: event => panel.handleKey(event)
                onTextEdited: Launcher.query = text
            }

            Text {
                anchors.fill: field
                verticalAlignment: Text.AlignVCenter
                visible: field.text === ""
                text: Launcher.placeholder
                color: Theme.placeholder
                font: field.font
                elide: Text.ElideRight
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.separator
            visible: results.height > 0 || message.visible
        }

        Loader {
            id: results
            width: parent.width
            height: item ? Math.min(item.implicitHeight, panel.maxListHeight) : 0
            source: Launcher.view.toString() !== "" ? Launcher.view : Qt.resolvedUrl("ResultList.qml")
        }

        Text {
            id: message
            width: parent.width
            height: visible ? 44 : 0
            leftPadding: 22
            rightPadding: 22
            verticalAlignment: Text.AlignVCenter
            visible: text !== ""
            text: Launcher.flash !== "" ? Launcher.flash
                : (results.item?.count === 0 && field.text !== "") ? Launcher.emptyText : ""
            color: Theme.textDim
            font.family: Theme.fontFamily
            font.pixelSize: 14 * Theme.textScale
            elide: Text.ElideRight
        }
    }

    Connections {
        target: Launcher
        function onQueryChanged() {
            if (field.text !== Launcher.query)
                field.text = Launcher.query
        }
    }
}
