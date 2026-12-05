#pragma once
#include "game_src/unresolved/season_profile.hpp"

namespace roadwars {
// Host storage operations; original profile bytes are handled by the portable codec.
class SeasonProfileHost {
  public:
    virtual ~SeasonProfileHost() = default;
    virtual Result list_seasons(std::vector<std::string>& names, std::string& error) = 0;
    virtual Result read_season(std::string_view name, SeasonProfile&, std::string& error) = 0;
    virtual Result write_season(std::string_view name, const SeasonProfile&, std::string& error) = 0;
    virtual Result erase_season(std::string_view name, std::string& error) = 0;
    virtual Result persist_unlocks(ResourceStore&, std::string&) { return Result::ok; }
};
} // namespace roadwars
