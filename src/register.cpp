#include "register.hpp"

#include "search/register_search.hpp"
#include "text/markdown_view.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerText(ctx);
}

} // namespace hello
