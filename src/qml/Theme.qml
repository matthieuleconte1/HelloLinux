pragma Singleton
import QtQuick

// Jetons de l'apparence. Valeurs provisoires (thème « Default » façon Pond) ; la tâche 3 les lira depuis
// HelloStyle.tokens.
QtObject {
    property color background: "#181818"
    property color surface: "#262626"
    property color separator: "#303030"
    property color text: "#FFFFFF"
    property color textDim: Qt.rgba(1, 1, 1, 0.6)
    property color placeholder: Qt.rgba(1, 1, 1, 0.2)
    property color accent: "#CBA6F7"
    property color selection: surface
    property color selectionText: text
    property real radius: 20
    property real rowHeight: 44
    property string fontFamily: Qt.application.font.family
    property string fontMono: "monospace"
    property real textScale: 1.0
}
