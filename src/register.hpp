#pragma once

namespace hello {

class ApplicationContext;

// Publie à QML les objets du cœur (Launcher, Settings) et le fournisseur d'icônes.
void registerCore(ApplicationContext& ctx);

// Appelle register<Lot>(ctx) de chaque lot, avant le chargement du QML.
void registerAll(ApplicationContext& ctx);

} // namespace hello
