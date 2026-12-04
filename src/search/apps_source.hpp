#pragma once

#include <QList>
#include <QString>

#include "core/item.hpp"
#include "core/registries.hpp"

namespace hello {

struct App;
class AppIndex;
class DesktopActions;
class LauncherModel;
class Settings;
class Usage;

// Construit une ligne de résultat pour une application (miroir de model.py:_app_item / _launch).
Item makeAppItem(const App& app, const QList<int>& pids, const QString& query, AppIndex& apps, Usage& usage,
                 Settings& settings, LauncherModel& launcher, DesktopActions& desktop);

// Source Scored des applications pour la recherche racine.
class AppsSource : public RootSource {
public:
    AppsSource(AppIndex& apps, Usage& usage, Settings& settings, LauncherModel& launcher,
               DesktopActions& desktop);

    Placement placement() const override { return Placement::Scored; }
    int priority() const override { return 0; }
    void collect(const RootQuery& query, std::vector<Scored>& out) override;

private:
    AppIndex& m_apps;
    Usage& m_usage;
    Settings& m_settings;
    LauncherModel& m_launcher;
    DesktopActions& m_desktop;
};

} // namespace hello
