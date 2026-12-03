#pragma once

#include <QString>
#include <QStringView>
#include <optional>

namespace hello::fuzzy {

// Minuscules (casefold), sans accents (NFD sans marques combinantes) : « Éditeur » → « editeur ».
QString fold(QStringView s);

// Score de correspondance (plus haut = meilleur), nullopt si pas de correspondance.
// `query` et `target` doivent déjà être normalisés avec `fold`.
std::optional<int> score(QStringView query, QStringView target);

// Tous les mots de la requête sont des préfixes de mots du texte.
bool wordsMatch(QStringView query, QStringView text);

} // namespace hello::fuzzy
