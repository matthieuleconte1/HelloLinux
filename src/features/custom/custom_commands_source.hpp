#pragma once

#include <QString>
#include <optional>
#include <vector>

#include "core/registries.hpp"

namespace hello {

class DesktopActions;
class LauncherModel;
class OutputHost;
class Settings;
class Usage;

struct CustomCommandSpec {
    QString id;
    QString name;
    QString keyword;
    QString command;
    QString mode; // "app", "terminal", "silent"
};

// Source racine Scored pour les commandes personnalisées (argument {}).
class CustomCommandsSource : public RootSource {
public:
    CustomCommandsSource(Settings& settings, Usage& usage, LauncherModel& launcher, DesktopActions& desktop,
                         OutputHost& outputHost);

    Placement placement() const override { return Placement::Scored; }
    void collect(const RootQuery& query, std::vector<Scored>& out) override;

    static std::vector<CustomCommandSpec> loadSpecs(const Settings& settings);

private:
    Item makeCustomItem(const CustomCommandSpec& spec, const std::optional<QString>& argument) const;

    Settings& m_settings;
    Usage& m_usage;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
    OutputHost& m_outputHost;
};

} // namespace hello
