#pragma once

namespace hello {

class ApplicationContext;

// Enregistre Usage, AppIndex, les sources de recherche racine (suggestions, apps, commandes) et les
// commandes associées.
void registerSearch(ApplicationContext& ctx);

} // namespace hello
