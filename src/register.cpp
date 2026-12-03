#include "register.hpp"

#include "features/shell/register_shell.hpp"
#include "search/register_search.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerShellFeatures(ctx);
}

} // namespace hello
