#include "register.hpp"

#include "features/uninstall/uninstall_mode.hpp"
#include "features/shell/register_shell.hpp"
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
    registerShellFeatures(ctx);
}

} // namespace hello
