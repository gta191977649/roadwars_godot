#pragma once
#include "game_src/interfaces/frontend_presentation.hpp"
#include <string>

namespace roadwars {
// Explicit presentation inputs. Preview values are never race or network state.
struct FrontendOptionRow {
    std::string label;
    std::vector<std::string> values;
    std::size_t selected{};
    bool available{true};
    std::string id{}; // Stable modern option identifier; independent of display text.
};
struct FrontendPreviewRacer {
    std::string character, name;
    int points{}, cash{};
    bool finished{true};
    std::string total_time;
};
struct FrontendCustomState {
    std::string screen, variant;
    std::size_t selected{};
    double elapsed{};
    std::array<float, 2> action_radii{{72, 36}};
    double action_pulse_elapsed{};
    std::vector<FrontendOptionRow> rows;
    std::vector<FrontendPreviewRacer> racers;
    std::string track{"Dark Forest"}, message;
    std::string best_time{"NO RECORD"}, best_lap{"NO RECORD"};
    std::map<std::string, std::string> fields;
    float loading_progress{};
    bool preview_data{true};
};
void advance_frontend_action_icons(FrontendCustomState&, std::size_t selected, double elapsed);
Result load_frontend_summary_records(ResourceStore&, FrontendCustomState&, std::string& error);
Result frontend_custom_rows(ResourceStore&, std::string_view screen,
                            std::vector<FrontendOptionRow>&, std::string& error,
                            std::string_view variant = {}, std::size_t item_index = 0);
class FrontendCustom {
  public:
    static bool supports(std::string_view screen);
    static Result draw(FrontendCanvas&, const FrontendCustomState&, std::string& error);
};
} // namespace roadwars
