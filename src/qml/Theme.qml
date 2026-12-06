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
    // KWin floute derrière la carte : carte translucide, ombre seulement à l'extérieur.
    readonly property bool blurBehind: tokens.blurBehind ?? false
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
    readonly property real microFontSize: tokens.microFontSize * textScale
    readonly property real captionFontSize: tokens.captionFontSize * textScale
    readonly property real tableFontSize: tokens.tableFontSize * textScale
    readonly property real bodyFontSize: tokens.bodyFontSize * textScale
    readonly property real proseFontSize: tokens.proseFontSize * textScale
    readonly property real subtitleFontSize: tokens.subtitleFontSize * textScale
    readonly property real headingFontSize: tokens.headingFontSize * textScale
    readonly property real titleFontSize: tokens.titleFontSize * textScale
    readonly property real displayFontSize: tokens.displayFontSize * textScale

    // Rayons et mesures
    readonly property real radius: tokens.radius
    readonly property real rowRadius: tokens.rowRadius
    readonly property real tileRadius: tokens.tileRadius
    readonly property real iconRadius: tokens.iconRadius
    readonly property real quoteBarRadius: tokens.quoteBarRadius
    readonly property real codeRadius: tokens.codeRadius
    readonly property real padding: tokens.padding
    readonly property real spacing: tokens.spacing
    readonly property real fieldHeight: tokens.fieldHeight
    readonly property real footerHeight: tokens.footerHeight
    readonly property real sectionHeight: tokens.sectionHeight
    readonly property real tileHeight: tokens.tileHeight
    readonly property real glyphSize: tokens.glyphSize
    readonly property real badgeSize: tokens.badgeSize
    readonly property real strokeWidth: tokens.strokeWidth
    readonly property real caretWidth: tokens.caretWidth
    readonly property int caretBlinkMs: tokens.caretBlinkMs
    readonly property real shadowMargin: tokens.shadowMargin
    readonly property real rowHeight: tokens.rowHeight
    readonly property real iconSize: tokens.iconSize
    readonly property real panelWidth: tokens.panelWidth
    readonly property real panelHeight: tokens.panelHeight
    readonly property real panelMinTop: tokens.panelMinTop
    readonly property real panelUpperFraction: tokens.panelUpperFraction

    // Mouvement (StyleService : durées à 0 quand les animations sont coupées, dans Hello ou le bureau).
    // xxxMs + xxxCurve : ressort échantillonné pour les animateurs (easing.type: Easing.BezierSpline).
    // xxxSpring + xxxDamping : paramètres d'un SpringAnimation, qui repart de sa vitesse si la cible change.
    readonly property bool animations: tokens.animations
    readonly property int animationMs: tokens.animationMs
    readonly property int closeMs: tokens.closeMs
    readonly property int launchMs: tokens.launchMs
    readonly property int hoverMs: tokens.hoverMs
    readonly property int openMs: tokens.openMs
    readonly property var openCurve: tokens.openCurve
    readonly property real openDistance: tokens.openDistance
    readonly property int arriveMs: tokens.arriveMs
    readonly property var arriveCurve: tokens.arriveCurve
    readonly property real arriveDistance: tokens.arriveDistance
    readonly property int arriveFirstMs: tokens.arriveFirstMs
    readonly property int arriveStepMs: tokens.arriveStepMs
    readonly property int arriveRows: tokens.arriveRows
    readonly property int footerArriveOrder: tokens.footerArriveOrder
    readonly property int enterMs: tokens.enterMs
    readonly property var enterCurve: tokens.enterCurve
    readonly property real enterDistance: tokens.enterDistance
    readonly property int menuMs: tokens.menuMs
    readonly property var menuCurve: tokens.menuCurve
    readonly property real menuDistance: tokens.menuDistance
    readonly property real glideSpring: tokens.glideSpring
    readonly property real glideDamping: tokens.glideDamping
    readonly property real fitSpring: tokens.fitSpring
    readonly property real fitDamping: tokens.fitDamping
    readonly property real morphSpring: tokens.morphSpring
    readonly property real morphDamping: tokens.morphDamping
    readonly property real scrollSpring: tokens.scrollSpring
    readonly property real scrollDamping: tokens.scrollDamping
    readonly property real pageSpring: tokens.pageSpring
    readonly property real pageDamping: tokens.pageDamping
    readonly property real springEpsilon: tokens.springEpsilon
    readonly property real slide: tokens.slide

    // Délai d'arrivée d'un élément de la cascade (ordre plafonné aux premières lignes).
    function arriveDelay(order) {
        return arriveFirstMs + Math.min(order, arriveRows - 1) * arriveStepMs
    }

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
