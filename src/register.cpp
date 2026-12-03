#include "register.hpp"

#include "features/uninstall/uninstall_mode.hpp"
#include "search/register_search.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerUninstall(ctx);
}

} // namespace hello
