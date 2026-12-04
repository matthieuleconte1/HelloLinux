pragma Singleton
import QtQuick
import Hello.Core

// Jetons de l'apparence, lus depuis HelloStyle.tokens (StyleService, C++). Aucun composant n'écrit de couleur,
// de taille ni de police en dur : tout passe par ici.
QtObject {
    readonly property var tokens: HelloStyle.tokens
    readonly property string style: HelloStyle.style

    // Couleurs
    readonly property color background: tokens.background
    readonly property color surface: tokens.surface
    readonly property color separator: tokens.separator
    readonly property color text: tokens.text
    readonly property color textDim: tokens.textDim
    readonly property color placeholder: tokens.placeholder
    readonly property color accent: tokens.accent
    readonly property color hover: tokens.hover
    readonly property color selection: tokens.selection
    readonly property color selectionText: tokens.text
    readonly property color tileBackground: tokens.tileBackground
    readonly property color tileSelection: tokens.tileSelection
    readonly property color badgeBorder: tokens.badgeBorder
    readonly property color badgeBackground: tokens.badgeBackground
    readonly property color cardBorder: tokens.cardBorder
    readonly property color gradientTop: tokens.gradientTop
    readonly property color gradientBottom: tokens.gradientBottom
    readonly property color shadow: tokens.shadow

    // Polices
    readonly property string serifFamily: tokens.serifFamily
    readonly property string fontFamily: tokens.fontFamily
    readonly property string fontMono: tokens.monoFamily
    readonly property real textScale: tokens.textScale
    readonly property real fieldFontSize: tokens.fieldFontSize * textScale
    readonly property real tileFontSize: tokens.tileFontSize * textScale
    readonly property real rowFontSize: tokens.rowFontSize * textScale
    readonly property real smallFontSize: tokens.smallFontSize * textScale
    readonly property real footerFontSize: tokens.footerFontSize * textScale

    // Rayons et mesures
    readonly property real radius: tokens.radius
    readonly property real rowRadius: tokens.rowRadius
    readonly property real tileRadius: tokens.tileRadius
    readonly property real iconRadius: tokens.iconRadius
    readonly property real padding: tokens.padding
    readonly property real spacing: tokens.spacing
    readonly property real fieldHeight: tokens.fieldHeight
    readonly property real footerHeight: tokens.footerHeight
    readonly property real sectionHeight: tokens.sectionHeight
    readonly property real tileHeight: tokens.tileHeight
    readonly property real glyphSize: tokens.glyphSize
    readonly property real badgeSize: tokens.badgeSize
    readonly property real strokeWidth: tokens.strokeWidth
    readonly property real shadowMargin: tokens.shadowMargin
    readonly property real rowHeight: tokens.rowHeight
    readonly property real iconSize: tokens.iconSize
    readonly property real panelWidth: tokens.panelWidth
    readonly property real panelHeight: tokens.panelHeight
    readonly property real panelMinTop: tokens.panelMinTop
    readonly property real panelUpperFraction: tokens.panelUpperFraction

    // Mouvement
    readonly property bool animations: tokens.animations
    readonly property int animationMs: animations ? tokens.animationMs : 0
    readonly property real slide: tokens.slide

    // Composant d'une peau : style/<style>/<nom>.qml.
    function styleComponent(name) {
        return Qt.resolvedUrl(`style/${style}/${name}.qml`)
    }

    // Source d'image d'une icône fine (blanche par défaut).
    function glyphSource(name, color) {
        if (!name)
            return ""
        return `image://hello/symbol/${encodeURIComponent(color ?? "#FFFFFF")}/${encodeURIComponent(name)}`
    }
}
