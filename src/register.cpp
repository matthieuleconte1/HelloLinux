#include "register.hpp"

#include "agent/agent_mode.hpp"
#include "features/uninstall/uninstall_mode.hpp"
#include "search/register_search.hpp"
#include "style/style_service.hpp"
#include "text/markdown_view.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerUninstall(ctx);
    registerStyle(ctx);
    registerText(ctx);
    registerAgent(ctx);
}

} // namespace hello
