#include "register.hpp"

#include "search/register_search.hpp"
#include "system/register_system.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerSystem(ctx);
}

} // namespace hello
