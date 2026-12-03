#include "register.hpp"

#include "search/register_search.hpp"
#include "style/style_service.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerStyle(ctx);
}

} // namespace hello
