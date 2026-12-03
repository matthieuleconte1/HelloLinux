#include "features/shell/register_shell.hpp"

#include <QObject>
#include <QtQml>
#include <memory>

#include "core/application_context.hpp"
#include "core/paths.hpp"
#include "features/custom/custom_commands_source.hpp"
#include "features/files/file_url_source.hpp"
#include "features/files/files_service.hpp"
#include "features/files/folder_jump.hpp"
#include "features/focus/focus_command.hpp"
#include "features/panel/plasma_panel.hpp"
#include "features/process/ports_service.hpp"
#include "features/process/process_service.hpp"
#include "features/shell/desktop_actions.hpp"
#include "features/shell/output_host.hpp"
#include "features/shell/shell_history.hpp"
#include "features/shell/shell_source.hpp"
#include "features/shell/shell_utils.hpp"
#include "features/stats/stats_host.hpp"
#include "search/app_index.hpp"
#include "search/usage.hpp"

namespace hello {

void registerShellFeatures(ApplicationContext& ctx) {
    auto& usage = ctx.service<Usage>();
    auto& apps = ctx.service<AppIndex>();
    auto& settings = ctx.settings();
    auto& launcher = ctx.launcher();
    auto& registries = ctx.registries();

    auto& desktop = ctx.addService<DesktopActions>(std::make_unique<DefaultDesktopActions>(settings));
    auto& pathCache = ctx.addService(std::make_unique<ShellPathCache>());
    pathCache.loadUserPathAsync(desktop.userShell());
    auto& history = ctx.addService(
        std::make_unique<ShellHistory>(Paths::dataDir() + QStringLiteral("/shell_history.json"), settings));
    auto& outputHost =
        ctx.addService(std::make_unique<OutputHost>(launcher, settings, desktop, history, pathCache));
    auto& files = ctx.addService(std::make_unique<FilesService>(launcher, usage, desktop));
    auto& folderJump = ctx.addService(std::make_unique<FolderJump>(usage, settings));
    auto& processes = ctx.addService(std::make_unique<ProcessService>(launcher));
    auto& ports = ctx.addService(std::make_unique<PortsService>(launcher, desktop, processes));
    auto& panelService = ctx.addService(std::make_unique<PlasmaPanelService>(launcher));
    auto& statsHost = ctx.addService(std::make_unique<StatsHost>(launcher, usage));

    QObject::connect(&folderJump, &FolderJump::loaded, &launcher, &LauncherModel::refresh);
    QObject::connect(&ports, &PortsService::loaded, &launcher, &LauncherModel::refresh);

    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Output", &outputHost);
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "Stats", &statsHost);

    // Modes : sortie terminal, panneau Plasma, statistiques.
    registries.addMode(new OutputMode(outputHost));
    registries.addMode(new StatsMode(launcher, registries, apps, usage, settings, files));
    if (panelService.available()) registries.addMode(new PanelMode(panelService));

    // Sources racine : file:// (Intercept), terminal/fichiers/processus/ports/ip (Leading),
    // commandes perso & mode focus (Scored), historique shell (Fallback).
    registries.addRootSource(std::make_unique<FileUrlRootSource>(files, launcher, desktop));
    registries.addRootSource(std::make_unique<TerminalRootSource>(
        settings, launcher, desktop, history, outputHost, files, folderJump, processes, ports));
    registries.addRootSource(
        std::make_unique<CustomCommandsSource>(settings, usage, launcher, desktop, outputHost));
    registries.addRootSource(std::make_unique<FocusCommandSource>(settings, usage, launcher));
    registries.addRootSource(std::make_unique<ShellHistoryFallbackSource>(settings, launcher, desktop,
                                                                          history, pathCache, outputHost));

    // Commandes : statistiques et panneau Plasma.
    registries.addCommand(Command{
        .id = QStringLiteral("cmd.stats"),
        .title = QStringLiteral("Statistiques d'utilisation"),
        .subtitle = QStringLiteral("Apps les plus utilisées, historique et raccourcis appris"),
        .keywords = QStringLiteral("stats statistiques usage frequent utilisation historique"),
        .icon = Icon::symbol(QStringLiteral("hello-stats-symbolic"), QStringLiteral("#2190A4")),
        .action = [&launcher] { launcher.enter(QStringLiteral("stats")); },
        .suggested = false,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });

    if (panelService.available()) {
        registries.addCommand(Command{
            .id = QStringLiteral("cmd.panel"),
            .title = QStringLiteral("Panneau Plasma"),
            .subtitle = QStringLiteral("Visibilité : %1").arg(panelService.cachedTitle()),
            .keywords = QStringLiteral("panneau barre des taches menu bar masquer afficher autohide cacher"),
            .icon = Icon::symbol(QStringLiteral("hello-panel-symbolic"), QStringLiteral("#613583")),
            .action =
                [&launcher, &panelService] {
                    panelService.queryMode();
                    launcher.enter(QStringLiteral("panel"));
                },
            .suggested = true,
            .actionTitle = QStringLiteral("Ouvrir"),
            .secondary = std::nullopt,
        });
        for (const PlasmaPanelModeSpec& spec : PLASMA_PANEL_MODES) {
            const QString value = QString::fromLatin1(spec.value);
            const QString title = QString::fromUtf8(spec.title);
            registries.addCommand(Command{
                .id = QStringLiteral("cmd.panel.") + value,
                .title = QStringLiteral("Panneau : %1").arg(title),
                .subtitle = QString::fromUtf8(spec.detail),
                .keywords = QStringLiteral("panneau barre taches masquer autohide"),
                .icon = Icon::symbol(QString::fromLatin1(spec.icon), QStringLiteral("#613583")),
                .action = [&panelService, value, title] { panelService.applyMode(value, title); },
                .suggested = false,
                .actionTitle = QStringLiteral("Appliquer"),
                .secondary = std::nullopt,
            });
        }
    }
}

} // namespace hello
