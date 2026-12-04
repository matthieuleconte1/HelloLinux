#pragma once

#include "settings-ui/settings_host.hpp"

namespace hello {

class ApplicationContext;

// Enregistre le view host SettingsHost, la commande cmd.settings et branche /model sur l'onglet IA.
SettingsHost& registerSettingsUiWith(ApplicationContext& ctx, SettingsDeps deps);
void registerSettingsUi(ApplicationContext& ctx);

} // namespace hello
