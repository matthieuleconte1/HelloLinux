import QtQuick
import Hello

// Pastille de sélection d'une ligne (style « default ») : fond arrondi un peu plus clair, survol identique.
Rectangle {
    property bool selected: false
    property bool hovered: false

    radius: Theme.rowRadius
    color: selected || hovered ? Theme.selection : "transparent"
}
