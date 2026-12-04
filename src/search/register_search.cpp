#include "search/register_search.hpp"

#include <QObject>
#include <memory>

#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/paths.hpp"
#include "search/app_index.hpp"
#include "search/apps_source.hpp"
#include "search/commands_source.hpp"
#include "search/usage.hpp"

namespace hello {

void registerSearch(ApplicationContext& ctx) {
    auto& usage = ctx.addService(
        std::make_unique<Usage>(Paths::dataDir() + QStringLiteral("/usage.json"), ctx.settings()));
    auto& apps = ctx.addService(std::make_unique<AppIndex>());
    auto& desktop = ctx.service<DesktopActions>();

    QObject::connect(&apps, &AppIndex::appsChanged, &ctx.launcher(), &LauncherModel::refresh);

    auto& registries = ctx.registries();
    registries.addRootSource(std::make_unique<SuggestionsSource>(apps, registries, usage, ctx.settings(),
                                                                 ctx.launcher(), desktop));
    registries.addRootSource(
        std::make_unique<AppsSource>(apps, usage, ctx.settings(), ctx.launcher(), desktop));
    registries.addRootSource(std::make_unique<CommandsSource>(registries, usage));

    registries.addCommand(Command{
        .id = QStringLiteral("cmd.reload"),
        .title = QStringLiteral("Recharger les applications"),
        .subtitle = QStringLiteral("Relancer l'indexation"),
        .keywords = QStringLiteral("reload refresh index apps"),
        .icon = Icon::symbol(QStringLiteral("hello-refresh-symbolic")),
        .action =
            [&apps, &ctx] {
                apps.refresh();
                ctx.launcher().showFlash(QStringLiteral("Applications rechargées"));
            },
        .suggested = false,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });

    registries.addCommand(Command{
        .id = QStringLiteral("cmd.resetstats"),
        .title = QStringLiteral("Réinitialiser les statistiques d'utilisation"),
        .subtitle = QStringLiteral("Oublie la fréquence et les raccourcis appris"),
        .keywords = QStringLiteral("reset reinitialiser stats statistiques usage oublier"),
        .icon = Icon::symbol(QStringLiteral("hello-reset-symbolic"), QStringLiteral("#E01B24")),
        .action =
            [&usage, &ctx] {
                usage.reset();
                ctx.launcher().showFlash(QStringLiteral("Statistiques réinitialisées"));
                ctx.launcher().refresh();
            },
        .suggested = false,
        .actionTitle = QStringLiteral("Réinitialiser"),
        .secondary = std::nullopt,
    });
}

} // namespace hello
