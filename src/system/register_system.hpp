#pragma once

namespace hello {

class ApplicationContext;
class Desktop;

// Service Desktop (gestionnaire de fichiers, terminal, éditeur), utile aux autres lots : créé au premier
// appel.
Desktop& desktopService(ApplicationContext& ctx);

// Fenêtre, ligne de commande, raccourci global, zone de notification, notifications, lancement à l'ouverture
// de session et mises à jour. Attend les services SingleInstance (ajouté par main) et AppIndex (lot
// recherche).
void registerSystem(ApplicationContext& ctx);

} // namespace hello
