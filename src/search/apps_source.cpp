#include "search/apps_source.hpp"

#include <QTimer>

#include "core/desktop_actions.hpp"
#include "core/launcher_model.hpp"
#include "core/settings.hpp"
#include "search/app_index.hpp"
#include "search/usage.hpp"

namespace hello {

Item makeAppItem(const App& app, const QList<int>& pids, const QString& query, AppIndex& apps, Usage& usage,
                 Settings& settings, LauncherModel& launcher, DesktopActions& desktop) {
    const bool isRunning = !pids.isEmpty();

    Item item;
    item.id = app.id;
    item.title = app.name;
    if (!app.detail.isEmpty()) item.subtitle = app.detail;
    item.icon = Icon::theme(app.icon);
    item.kind = ItemKind::App;
    if (isRunning) item.accessory = QStringLiteral("Ouverte");

    item.primary = Action{QStringLiteral("Ouvrir"), [app, query, &apps, &usage, &settings, &launcher] {
                              usage.record(app.id, query);
                              // Lancée avant de masquer le panneau : le jeton d'activation se demande pour sa
                              // surface, encore affichée.
                              if (!apps.launch(app)) {
                                  launcher.showFlash(QStringLiteral("Impossible d'ouvrir %1").arg(app.name));
                                  return;
                              }
                              const bool tint = settings.value(QStringLiteral("animations")).toBool() &&
                                                settings.value(QStringLiteral("launchEffects")).toBool();
                              emit launcher.requestHide(tint);
                          }};

    item.secondary = Action{QStringLiteral("Afficher le lanceur"), [path = app.path, &launcher, &desktop] {
                                emit launcher.requestHide(false);
                                desktop.reveal({path});
                            }};

    if (isRunning) {
        item.tertiary = Action{QStringLiteral("Quitter l'app"), [pids, name = app.name, &apps, &launcher] {
                                   apps.quit(pids);
                                   launcher.showFlash(QStringLiteral("%1 quittée").arg(name));
                                   QTimer::singleShot(600, &launcher, &LauncherModel::refresh);
                               }};
    }

    if (const auto& onUninstall = apps.uninstallHandler()) {
        item.remove = Action{QStringLiteral("Désinstaller"), [app, onUninstall] { onUninstall(app); }};
    }

    return item;
}

AppsSource::AppsSource(AppIndex& apps, Usage& usage, Settings& settings, LauncherModel& launcher,
                       DesktopActions& desktop)
    : m_apps(apps), m_usage(usage), m_settings(settings), m_launcher(launcher), m_desktop(desktop) {}

void AppsSource::collect(const RootQuery& query, std::vector<Scored>& out) {
    const QHash<QString, QList<int>> running = m_apps.running();
    for (const App& app : m_apps.apps()) {
        const std::optional<int> s = app.score(query.folded);
        if (!s) continue;
        const int total = *s + m_usage.boost(app.id, query.folded);
        const QList<int> pids = running.value(app.desktopId);
        out.push_back({total, [this, app, pids, q = query.trimmed] {
                           return makeAppItem(app, pids, q, m_apps, m_usage, m_settings, m_launcher,
                                              m_desktop);
                       }});
    }
}

} // namespace hello
