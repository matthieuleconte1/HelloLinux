#pragma once

#include <QString>

#include "core/item.hpp"
#include "core/registries.hpp"

namespace hello {

class AppIndex;
class DesktopActions;
class LauncherModel;
class Settings;
class Usage;

// Construit une ligne de résultat pour une commande (miroir de model.py:_command_item).
Item makeCommandItem(const Command& cmd, const QString& query, Usage& usage);

// Source Scored des commandes pour la recherche racine.
class CommandsSource : public RootSource {
public:
    CommandsSource(Registries& registries, Usage& usage);

    Placement placement() const override { return Placement::Scored; }
    int priority() const override { return 1; }
    void collect(const RootQuery& query, std::vector<Scored>& out) override;

private:
    Registries& m_registries;
    Usage& m_usage;
};

// Suggestions sur requête vide (Intercept priorité 0, miroir de model.py:_suggestions).
class SuggestionsSource : public RootSource {
public:
    SuggestionsSource(AppIndex& apps, Registries& registries, Usage& usage, Settings& settings,
                      LauncherModel& launcher, DesktopActions& desktop);

    Placement placement() const override { return Placement::Intercept; }
    int priority() const override { return 0; }
    std::optional<std::vector<Item>> intercept(const RootQuery& query) override;

private:
    AppIndex& m_apps;
    Registries& m_registries;
    Usage& m_usage;
    Settings& m_settings;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
};

} // namespace hello
