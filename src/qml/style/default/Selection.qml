import QtQuick
import Hello

// Pastille de sélection d'une ligne (style « default ») : fond arrondi un peu plus clair, survol identique.
// La teinte s'installe en douceur (select_transition de la 2.1).
Rectangle {
    property bool selected: false
    property bool hovered: false
    property bool pressed: false

    radius: Theme.rowRadius
    color: pressed ? Theme.tileSelection
        : (selected || hovered ? Theme.selection : Qt.rgba(Theme.selection.r, Theme.selection.g, Theme.selection.b, 0))

    Behavior on color {
        ColorAnimation {
            duration: Theme.hoverMs
            easing.type: Easing.OutCubic
        }
    }
}
