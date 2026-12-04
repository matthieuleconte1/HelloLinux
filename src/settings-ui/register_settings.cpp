#include "settings-ui/register_settings.hpp"

#include <QtQml>
#include <memory>
#include <utility>

#include "agent/agent_mode.hpp"
#include "core/application_context.hpp"
#include "core/desktop_actions.hpp"
#include "core/registries.hpp"
#include "features/clipboard/clipboard_store.hpp"
#include "features/clipboard/data_control.hpp"
#include "features/shell/shell_history.hpp"
#include "search/usage.hpp"
#include "system/autostart.hpp"
#include "system/hotkey.hpp"
#include "system/updater.hpp"
#include "system/window_controller.hpp"

namespace hello {

SettingsHost& registerSettingsUiWith(ApplicationContext& ctx, SettingsDeps deps) {
    auto* agent = deps.agent;
    auto& host = ctx.addService(std::make_unique<SettingsHost>(std::move(deps)));
    qmlRegisterSingletonInstance("Hello.Core", 1, 0, "SettingsHost", &host);

    ctx.registries().addCommand(Command{
        .id = QStringLiteral("cmd.settings"),
        .title = QStringLiteral("Réglages"),
        .subtitle = QStringLiteral("Raccourci, apparence, recherche, presse-papiers et IA"),
        .keywords = QStringLiteral("reglages parametres preferences settings options configuration"),
        .icon = Icon::symbol(QStringLiteral("hello-settings-symbolic")),
        .action =
            [&ctx, &host] {
                emit ctx.launcher().requestHide(false);
                host.open();
            },
        .suggested = true,
        .actionTitle = QStringLiteral("Ouvrir"),
        .secondary = std::nullopt,
    });

    if (agent) {
        agent->setSettingsOpener([&host](const QString& section) { host.open(section); });
    }

    return host;
}

void registerSettingsUi(ApplicationContext& ctx) {
    SettingsDeps deps{
        .settings = ctx.settings(),
        .engine = ctx.engine(),
        .desktop = ctx.findService<DesktopActions>(),
        .hotkey = ctx.findService<Hotkey>(),
        .autostart = ctx.findService<Autostart>(),
        .updater = ctx.findService<Updater>(),
        .window = ctx.findService<WindowController>(),
        .usage = ctx.findService<Usage>(),
        .clipboard = ctx.findService<ClipboardStore>(),
        .dataControl = ctx.findService<DataControl>(),
        .shellHistory = ctx.findService<ShellHistory>(),
        .agent = ctx.findService<agent::AgentService>(),
        .bindHotkey = {},
    };
    registerSettingsUiWith(ctx, std::move(deps));
}

} // namespace hello
