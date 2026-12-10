#pragma once
#include "game_src/unresolved/season_frontend_host.hpp"
#include <godot_cpp/variant/string.hpp>

namespace roadwars {
class SeasonProfileAdapter final : public SeasonProfileHost {
  public:
    explicit SeasonProfileAdapter(godot::String game_root) : game_root_(std::move(game_root)) {}
    Result list_seasons(std::vector<std::string>&, std::string&) override;
    Result read_season(std::string_view, SeasonProfile&, std::string&) override;
    Result write_season(std::string_view, const SeasonProfile&, std::string&) override;
    Result erase_season(std::string_view, std::string&) override;
    Result load_unlocks(ResourceStore&, std::string&);
    Result persist_unlocks(ResourceStore&, std::string&) override;

  private:
    godot::String game_root_;
    godot::String save_directory(std::string& error) const;
    godot::String save_path(std::string_view name, std::string& error) const;
};
} // namespace roadwars
