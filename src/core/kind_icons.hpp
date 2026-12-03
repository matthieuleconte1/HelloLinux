#pragma once

#include <QString>

#include "core/item.hpp"

namespace hello {

// Icône fine (hello-*-symbolic, ressource :/data/icons) qui représente un type d'élément.
QString kindIcon(ItemKind kind);
// Étiquette de la pastille du champ de recherche (« commande », « dossier »…).
QString kindLabel(ItemKind kind);
// Type affiché à droite d'une ligne (« Commande », « Application »…).
QString kindTitle(ItemKind kind);
// Icône fine dessinée pour une ligne : celle du type, sauf pour une commande ou un réglage qui garde son
// propre symbole (plus parlant que l'icône générique « commande »).
QString rowGlyph(const Item& item);

} // namespace hello
