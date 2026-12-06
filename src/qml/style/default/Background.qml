import QtQuick
import QtQuick.Effects
import Hello

// Fond de la carte (style « default ») : sombre translucide, léger dégradé chaud, ombre douce. Avec le flou de
// KWin, l'ombre est découpée à la forme de la carte : elle reste autour, sans assombrir le bureau flouté dessous.
Item {
    id: background

    readonly property real pad: Theme.shadowMargin * 2 + Math.abs(Theme.slide)

    Item {
        id: shadowLayer
        anchors.fill: parent
        anchors.margins: -background.pad
        layer.enabled: Theme.blurBehind
        layer.effect: MultiEffect {
            maskEnabled: true
            maskInverted: true
            maskSource: cardMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        RectangularShadow {
            x: background.pad
            y: background.pad
            width: background.width
            height: background.height
            radius: Theme.radius
            offset.y: Theme.slide / 2
            blur: Theme.shadowMargin
            spread: 0
            color: Theme.shadow
        }
    }

    Item {
        id: cardMask
        anchors.fill: shadowLayer
        visible: false
        layer.enabled: Theme.blurBehind

        Rectangle {
            x: background.pad
            y: background.pad
            width: background.width
            height: background.height
            radius: Theme.radius
            color: "black"
        }
    }

    Rectangle {
        id: card
        anchors.fill: parent
        radius: Theme.radius
        border.color: Theme.cardBorder
        border.width: Theme.strokeWidth
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.gradientTop }
            GradientStop { position: 1.0; color: Theme.gradientBottom }
        }
    }
}
