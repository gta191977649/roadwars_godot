#include "game_src/unresolved/race_frontend.hpp"
#include "game_src/unresolved/weapon_runtime.hpp"
#include <algorithm>
#include <cmath>

namespace roadwars {
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004242cb
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004246c0
bool AmmunitionNotices::push(std::string_view name, int remaining) {
    if (name.empty() || name.size() > 240 || remaining < 0)
        return false;
    const auto label = ResourceStore::canonical(name);
    for (auto& entry : entries_) {
        // Native iteration selects the first empty OR matching-prefix lane.
        if (entry.remaining == 0 || entry.text.starts_with(label)) {
            entry.text = label + " " + std::to_string(remaining);
            entry.remaining = 2;
            return true;
        }
    }
    return false;
}
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048cd1b
Result AmmunitionNotices::advance(float delta) {
    if (!std::isfinite(delta) || delta < 0)
        return Result::invalid_argument;
    for (auto& entry : entries_)
        entry.remaining = std::max(0.f, entry.remaining - delta);
    return Result::ok;
}
} // namespace roadwars
