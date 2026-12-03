#include "register.hpp"

#include "search/register_search.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
}

} // namespace hello
