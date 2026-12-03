#pragma once

#include "core/registries.hpp"

namespace hello {

class LauncherModel;
class Settings;
class Usage;

// Source racine Scored pour la commande dynamique « Activer / Désactiver le mode focus ».
class FocusCommandSource : public RootSource {
public:
    FocusCommandSource(Settings& settings, Usage& usage, LauncherModel& launcher);

    Placement placement() const override { return Placement::Scored; }
    void collect(const RootQuery& query, std::vector<Scored>& out) override;

private:
    Settings& m_settings;
    Usage& m_usage;
    LauncherModel& m_launcher;
};

} // namespace hello
