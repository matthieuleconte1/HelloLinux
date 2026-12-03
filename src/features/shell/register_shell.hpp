#pragma once

namespace hello {

class ApplicationContext;

// Enregistre les services, sources racine, commandes et modes du lot 5 (fichiers, shell, processus,
// commandes perso, panneau Plasma, statistiques, mode focus).
void registerShellFeatures(ApplicationContext& ctx);

} // namespace hello
