import QtQuick
import Hello

// Curseur du champ : glisse d'une position à l'autre sur le ressort de la sélection au lieu de sauter, et
// reste allumé pendant la frappe avant de reprendre son clignotement. TextInput place ce délégué lui-même
// (sans passer par un Behavior) : le délégué saute, le trait dessiné à l'intérieur rattrape en glissant.
Item {
    id: caret
    objectName: "smoothCursor"

    readonly property TextInput input: parent as TextInput
    property bool lit: true
    // Position affichée du trait, dans le repère du champ ; suit la vraie position (x) sur le ressort.
    property real shownX: x

    width: Theme.caretWidth
    height: input ? input.cursorRectangle.height : 0
    visible: input !== null && input.cursorVisible && input.activeFocus

    onXChanged: wake()

    function wake() {
        lit = true
        blink.restart()
    }

    Behavior on shownX {
        enabled: Theme.animations
        SpringAnimation {
            spring: Theme.glideSpring
            damping: Theme.glideDamping
            epsilon: Theme.springEpsilon
        }
    }

    Rectangle {
        x: caret.shownX - caret.x
        width: parent.width
        height: parent.height
        radius: width / 2
        color: Theme.accent
        visible: caret.lit
    }

    Timer {
        id: blink
        interval: Theme.caretBlinkMs
        repeat: true
        running: caret.visible
        onTriggered: caret.lit = !caret.lit
    }
}
