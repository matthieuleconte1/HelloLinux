#pragma once

namespace hello {

class ApplicationContext;

// Service DesktopActions (ouvrir, gestionnaire de fichiers, terminal, éditeur) dont dépendent la recherche et
// les lots : à appeler avant eux.
void registerDesktop(ApplicationContext& ctx);

// Fenêtre, ligne de commande, raccourci global, zone de notification, notifications, lancement à l'ouverture
// de session et mises à jour. Attend les services SingleInstance (ajouté par main) et AppIndex (lot
// recherche).
void registerSystem(ApplicationContext& ctx);

} // namespace hello
