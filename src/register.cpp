#include "register.hpp"

#include "features/uninstall/uninstall_mode.hpp"
#include "search/register_search.hpp"
#include "style/style_service.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerUninstall(ctx);
    registerStyle(ctx);
}

} // namespace hello
