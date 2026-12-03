import QtQuick
import QtQuick.Effects
import Hello

// Fond de la carte (style « default ») : sombre translucide, léger dégradé chaud, ombre douce.
Item {
    RectangularShadow {
        anchors.fill: card
        radius: card.radius
        offset.y: Theme.slide / 2
        blur: Theme.shadowMargin
        spread: 0
        color: Theme.shadow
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
