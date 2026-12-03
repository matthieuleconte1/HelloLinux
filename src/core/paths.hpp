#pragma once

#include <QString>

namespace hello {

// Emplacements des données, créés en 0700 au premier appel (comme settings.py).
struct Paths {
    static QString configDir();
    static QString dataDir();
    static QString clipDir();
};

} // namespace hello
