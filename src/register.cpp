#include "register.hpp"

#include "features/clipboard/clipboard_mode.hpp"
#include "features/colors/color_mode.hpp"
#include "features/emoji/emoji_mode.hpp"
#include "search/register_search.hpp"

namespace hello {

void registerAll(ApplicationContext& ctx) {
    registerCore(ctx);
    registerSearch(ctx);
    registerClipboard(ctx);
    registerEmoji(ctx);
    registerColors(ctx);
}

} // namespace hello
