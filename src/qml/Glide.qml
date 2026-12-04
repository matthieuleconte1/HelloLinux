import QtQuick
import Hello

// Surlignage qui glisse sous l'élément choisi, sur le ressort de sélection (matchedGeometryEffect, Glide de la
// 2.1) : seul lui bouge, la liste n'est pas remise en page. Placé sous le contenu ; `area` dans le repère du parent.
Item {
    id: glide

    property rect area: Qt.rect(0, 0, 0, 0)
    property bool shown: true
    // Faux le temps d'un saut net (liste refaite, ouverture) : le surlignage se pose sans glisser.
    property bool gliding: true
    readonly property bool springs: Theme.animations && gliding && shown

    // Saut net à la prochaine position, puis glissement de nouveau.
    function jump() {
        gliding = false
        Qt.callLater(() => glide.gliding = true)
    }

    onShownChanged: jump()

    x: area.x
    y: area.y
    width: area.width
    height: area.height
    visible: shown && width > 0 && height > 0

    Behavior on x {
        enabled: glide.springs
        SpringAnimation {
            spring: Theme.glideSpring
            damping: Theme.glideDamping
            epsilon: Theme.springEpsilon
        }
    }
    Behavior on y {
        enabled: glide.springs
        SpringAnimation {
            spring: Theme.glideSpring
            damping: Theme.glideDamping
            epsilon: Theme.springEpsilon
        }
    }
    Behavior on width {
        enabled: glide.springs
        SpringAnimation {
            spring: Theme.glideSpring
            damping: Theme.glideDamping
            epsilon: Theme.springEpsilon
        }
    }
    Behavior on height {
        enabled: glide.springs
        SpringAnimation {
            spring: Theme.glideSpring
            damping: Theme.glideDamping
            epsilon: Theme.springEpsilon
        }
    }
}
