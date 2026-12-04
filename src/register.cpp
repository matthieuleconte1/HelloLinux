#include "register.hpp"

#include "agent/agent_mode.hpp"
#include "features/clipboard/clipboard_mode.hpp"
#include "features/colors/color_mode.hpp"
#include "features/emoji/emoji_mode.hpp"
#include "features/grid/apps_mode.hpp"
#include "features/shell/register_shell.hpp"
#include "features/uninstall/uninstall_mode.hpp"
#include "search/register_search.hpp"
#include "settings-ui/register_settings.hpp"
#include "style/style_service.hpp"
#include "system/register_system.hpp"
#include "text/markdown_view.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerDesktop(ctx);
    registerSearch(ctx);
    registerAppsGrid(ctx);
    registerUninstall(ctx);
    registerStyle(ctx);
    registerText(ctx);
    registerShellFeatures(ctx);
    registerClipboard(ctx);
    registerEmoji(ctx);
    registerColors(ctx);
    registerSystem(ctx);
    registerAgent(ctx);
    registerSettingsUi(ctx);
}

} // namespace hello
