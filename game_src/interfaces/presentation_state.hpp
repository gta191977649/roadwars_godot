#pragma once
#include "game_src/interfaces/host.hpp"

namespace roadwars {
// Source identities are values, never native ObjectIDs, RIDs or resource pointers.
struct EntityId {
    std::uint64_t value{};
};
struct VisualAssetId {
    std::uint64_t value{};
};
} // namespace roadwars
