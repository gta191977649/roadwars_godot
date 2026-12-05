#include "game_src/unresolved/menu_frontend.hpp"
#include "game_src/unresolved/season_rules.hpp"
#include <algorithm>

namespace roadwars {
namespace {
constexpr std::string_view kSeasonNameCharacters =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz1234567890!@#$%&*[]-=+;:'/?.,<>~";
}
Result MenuFrontend::begin_season(std::string_view league, std::string& error) {
    SeasonProfile candidate;
    SeasonLeagueDefinition definition;
    if (load_season_league(resources_, league, definition, error) != Result::ok)
        return Result::unavailable;
    auto seed = race_request_.seed;
    if (!race_request_.season_factories)
        race_request_.season_factories = std::make_shared<SeasonFactoryState>();
    auto result = Result::unavailable;
    if (season_) {
        candidate = *season_;
        result = enter_season_league(resources_, definition, candidate, seed, error,
                                     race_request_.season_factories.get());
    } else
        result = initialize_season(resources_, candidate, character_, league, seed, error,
                                   race_request_.season_factories.get());
    if (result != Result::ok) {
        custom_.message = error;
        sounds_.push_back("Sfx/notavail.wav");
        return draw(error);
    }
    season_ = std::move(candidate);
    race_request_.seed = seed;
    garage_.reset();
    if (save_season(error) != Result::ok)
        return Result::unavailable;
    return prepare_season_race(error);
}
Result MenuFrontend::resume_season(SeasonProfile profile, std::string_view name,
                                   std::string& error) {
    race_request_.season_factories = std::make_shared<SeasonFactoryState>();
    if (profile.player_slot < 0 || profile.player_slot >= 6)
        return Result::invalid_argument;
    auto seed = race_request_.seed;
    if (ensure_season_factories(resources_, profile, seed, *race_request_.season_factories,
                                error) != Result::ok)
        return Result::unavailable;
    race_request_.seed = seed;
    season_name_ = name;
    character_ = profile.racers[profile.player_slot].character;
    season_ = std::move(profile);
    race_request_.mode = FrontendRaceMode::season;
    race_request_.profile_name = season_name_;
    race_request_.season_profile = season_;
    garage_.reset();
    if (season_->completed_races == season_->total_races) {
        SeasonLeagueDefinition definition;
        std::array<std::int32_t, 6> awards{};
        if (load_season_league(resources_, season_->league, definition, error) != Result::ok ||
            finish_season_league(definition, *season_, awards, error) != Result::ok)
            return Result::unavailable;
        if (season_->player_slot == 0 &&
            apply_season_unlocks(resources_, definition, error) != Result::ok)
            return Result::unavailable;
        if (season_->player_slot == 0 && season_host_ &&
            season_host_->persist_unlocks(resources_, error) != Result::ok)
            return Result::unavailable;
        race_request_.season_profile = season_;
        history_.clear();
        return navigate("select_league", error);
    }
    return prepare_season_race(error);
}
Result MenuFrontend::prepare_season_race(std::string& error) {
    if (!season_)
        return Result::unavailable;
    SeasonLeagueDefinition definition;
    SeasonRaceDefinition race;
    if (load_season_league(resources_, season_->league, definition, error) != Result::ok ||
        current_season_race(definition, *season_, race, error) != Result::ok)
        return Result::unavailable;
    race_request_.reverse = !race.forwards;
    track_ = race.track;
    race_request_.mode = FrontendRaceMode::season;
    if (prepare_race(error) != Result::ok)
        return Result::unavailable;
    history_.clear();
    history_.push_back("select_league");
    return navigate("start_race_summary", error);
}
Result MenuFrontend::show_season_standings(std::string& error) {
    if (!season_)
        return Result::unavailable;
    const bool complete = season_->completed_races >= season_->total_races;
    if (enter(complete ? "season_results" : "standings", error) != Result::ok)
        return Result::unavailable;
    custom_.preview_data = false;
    custom_.racers.clear();
    auto standings = *season_;
    sort_season_standings(standings);
    for (const auto& racer : standings.racers)
        custom_.racers.push_back({racer.character, racer.character, racer.points, racer.cash,
                                  true, {}});
    if (!complete) {
        SeasonLeagueDefinition definition;
        SeasonRaceDefinition race;
        if (load_season_league(resources_, season_->league, definition, error) != Result::ok ||
            current_season_race(definition, *season_, race, error) != Result::ok)
            return Result::unavailable;
        custom_.track = race.track;
        custom_.message = "RACES LEFT: " +
                          std::to_string(season_->total_races - season_->completed_races);
    }
    return draw(error);
}
Result MenuFrontend::show_season_results(const SeasonProfile& profile, std::string_view name,
                                         std::span<const FrontendPreviewRacer> racers,
                                         std::string_view track, std::string& error) {
    const auto result = show_race_results(racers, track, error);
    if (result != Result::ok)
        return result;
    season_ = profile;
    season_name_ = name;
    character_ = profile.racers[profile.player_slot].character;
    race_request_.mode = FrontendRaceMode::season;
    race_request_.season_profile = profile;
    race_request_.profile_name = name;
    custom_.fields.erase("LIVE_RACE");
    return draw(error);
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004576d2
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00457a41
Result MenuFrontend::refresh_season_names(std::string& error) {
    if (!season_host_) {
        error = "Season profile storage unavailable";
        return Result::unavailable;
    }
    std::vector<std::string> names;
    auto result = season_host_->list_seasons(names, error);
    if (result != Result::ok)
        return result;
    names.erase(std::remove_if(names.begin(), names.end(), [](const auto& name) {
                    return !valid_season_profile_name(name);
                }), names.end());
    if (names.size() > 10)
        names.resize(10);
    season_names_ = std::move(names);
    return Result::ok;
}
Result MenuFrontend::save_season(std::string& error) {
    if (!season_ || !season_host_)
        return Result::unavailable;
    if (season_->completed_races >= season_->total_races)
        return Result::ok; // The final on-disk snapshot precedes the league award.
    if (garage_ && update_season_racer(garage_->state(), season_->racers[season_->player_slot],
                                      error) != Result::ok)
        return Result::unavailable;
    const auto result = season_host_->write_season(season_name_, *season_, error);
    if (result == Result::ok) {
        race_request_.season_profile = season_;
        race_request_.profile_name = season_name_;
    }
    return result;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004582cb
Result MenuFrontend::advance_season_list(double elapsed, const FrontendInput& input,
                                         std::string& error) {
    const auto edge = [](bool now, bool old) { return now && !old; };
    if (custom_.fields.contains("SEASON_LOAD_ERROR")) {
        if (edge(input.accept, previous_.accept) || edge(input.back, previous_.back) ||
            edge(input.pointer_accept, previous_.pointer_accept)) {
            custom_.fields.erase("SEASON_LOAD_ERROR");
            custom_.message.clear();
            action_.clear();
        }
        previous_ = input;
        return draw(error);
    }
    const bool create = screen_ == "create_season";
    bool accept = edge(input.accept, previous_.accept);
    const int step = canvas_.font_height(FrontendFont::body) + 8;
    if ((input.pointer_moved || input.pointer_accept) && input.pointer_x >= 190 &&
        input.pointer_x < 620 && input.pointer_y >= 90) {
        const int row = static_cast<int>((input.pointer_y - 90) / step);
        if (row >= 0 && row < static_cast<int>(custom_.rows.size())) {
            selected_ = row;
            accept |= edge(input.pointer_accept, previous_.pointer_accept);
        }
    }
    const int dy = edge(input.down, previous_.down) - edge(input.up, previous_.up);
    if (!custom_.rows.empty())
        selected_ = std::clamp(selected_ + dy, 0, static_cast<int>(custom_.rows.size()) - 1);
    const bool editing = create && season_names_.size() < 10 &&
                         selected_ == static_cast<int>(season_names_.size());
    if (editing) {
        season_cursor_ = std::min(season_cursor_, season_edit_name_.size());
        if (edge(input.change_case, previous_.change_case)) {
            // 00616730 contains the original font byte order. The portable editor
            // exposes its ASCII subset; storage validation still rejects path syntax.
            const char current = season_cursor_ < season_edit_name_.size()
                                     ? season_edit_name_[season_cursor_] : ' ';
            const auto index = kSeasonNameCharacters.find(current == ' ' ? '~' : current);
            char next = index != std::string_view::npos && index + 1 < kSeasonNameCharacters.size()
                            ? kSeasonNameCharacters[index + 1] : kSeasonNameCharacters.front();
            if (next == '~')
                next = ' ';
            season_edit_name_.resize(season_cursor_);
            season_edit_name_.push_back(next);
        }
        if (edge(input.left, previous_.left) && season_cursor_)
            --season_cursor_;
        if (edge(input.right, previous_.right) && season_cursor_ < season_edit_name_.size())
            ++season_cursor_;
        if (edge(input.backspace, previous_.backspace)) {
            season_edit_name_.resize(season_cursor_);
            if (season_cursor_)
                --season_cursor_;
        }
        if (edge(input.delete_key, previous_.delete_key))
            season_edit_name_.resize(season_cursor_);
        for (unsigned char letter : input.text) {
            // The original editor writes at the cursor and truncates the suffix.
            if (letter < 32 || letter > 126 || std::string_view("<>:\"/\\|?*~").find(letter) !=
                                                     std::string_view::npos)
                continue;
            if (letter != ' ' && kSeasonNameCharacters.find(letter) == std::string_view::npos)
                continue;
            const char value = static_cast<char>(letter);
            season_edit_name_.resize(season_cursor_);
            season_edit_name_.push_back(value);
            if (season_cursor_ < 22)
                ++season_cursor_;
        }
        custom_.rows.back().label = season_edit_name_;
        custom_.fields["EDIT_ROW"] = std::to_string(selected_);
        custom_.fields["EDIT_CURSOR"] = std::to_string(season_cursor_);
    } else {
        custom_.fields.erase("EDIT_ROW");
        custom_.fields.erase("EDIT_CURSOR");
    }
    if (edge(input.back, previous_.back)) {
        previous_ = input;
        return navigate("season_type", error);
    }
    if (!editing && create && edge(input.delete_key, previous_.delete_key) &&
        !custom_.rows.empty()) {
        season_name_ = season_names_[selected_];
        season_dialog_ = "delete_season";
        season_dialog_return_ = screen_;
        variant_ = season_dialog_;
        previous_ = input;
        return navigate("dialog", error);
    }
    if (accept && !custom_.rows.empty() && (!create || editing)) {
        if (create) {
            season_name_ = editing ? season_edit_name_ : season_names_[selected_];
            while (!season_name_.empty() && season_name_.back() == ' ')
                season_name_.pop_back();
            if (season_name_.empty())
                season_name_ = "NEW SEASON";
            if (!valid_season_profile_name(season_name_)) {
                custom_.message = "INVALID SEASON NAME";
            } else {
                const auto existing = std::find_if(season_names_.begin(), season_names_.end(),
                    [&](const auto& name) { return ResourceStore::canonical(name) ==
                                                  ResourceStore::canonical(season_name_); });
                if (existing != season_names_.end()) {
                    season_dialog_ = "replace_season";
                    season_dialog_return_ = screen_;
                    variant_ = season_dialog_;
                    previous_ = input;
                    return navigate("dialog", error);
                }
                history_.push_back("create_season");
                previous_ = input;
                return navigate("select_character", error);
            }
        } else {
            SeasonProfile loaded;
            auto result = season_host_->read_season(season_names_[selected_], loaded, error);
            if (result == Result::ok) {
                const auto name = season_names_[selected_];
                previous_ = input;
                result = resume_season(std::move(loaded), name, error);
                if (result == Result::ok)
                    return result;
                season_.reset();
                garage_.reset();
                race_request_.season_profile.reset();
                race_request_.profile_name.clear();
            }
            custom_.message = error.empty() ? "PROFILE DATA IS UNAVAILABLE OR INVALID" : error;
            custom_.fields["SEASON_LOAD_ERROR"] = "1";
            action_ = "season_load_error:" + custom_.message;
            sounds_.push_back("Sfx/notavail.wav");
        }
    }
    previous_ = input;
    time_ += elapsed;
    return draw(error);
}
} // namespace roadwars
