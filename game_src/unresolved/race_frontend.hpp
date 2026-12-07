#pragma once
#include "game_src/unresolved/bitmap.hpp"
#include "game_src/unresolved/resource_store.hpp"
#include <memory>
#include <optional>

namespace roadwars {
struct HudRect {
    int x{}, y{}, width{}, height{};
};
// New portable representations, not recovered original class or source-path claims.
struct FrontendRacer {
    Vec3 position;
    std::size_t character_index{};
    bool hidden_on_map{}, eliminated{}, finished{};
    std::string name;
    std::array<float, 10> lap_times{};
    int completed_laps{};
};
// New value interface for the live native time-table calculation at00489fbb.
struct RaceLapSummary {
    float best_lap{}, total{};
    bool best_dnf{}, total_dnf{};
};
Result race_lap_summary(const FrontendRacer&, int total_laps, RaceLapSummary&);
std::string format_race_time(float seconds, std::string_view no_record = "NO RECORD");
struct RaceTimeRecord {
    float seconds{};
    std::string user{"NONE"}, character{"NONE"};
    bool improved{};
};
struct RaceTimeRecords {
    RaceTimeRecord best_lap, best_total;
};
Result load_race_time_records(ResourceStore&, std::string_view track, RaceTimeRecords&);
struct FrontendRaceInfo {
    int completed_laps{}, total_laps{}, rank{}, racer_count{};
};
struct FrontendEquipmentFrame {
    int selected_item{};
    std::array<int, 3> ammunition{};
    std::array<bool, 3> present{};
    int nitrous_ammunition{};
    bool weapons_unlocked{};
    float internal_hp{}, maximum_internal_hp{};
    std::array<float, 4> armor_hp{}, maximum_armor_hp{};
};
struct AmmunitionNotice {
    std::string text;
    float remaining{};
};
// Four original fixed text lanes, with simulation-owned lifetimes.
class AmmunitionNotices {
  public:
    bool push(std::string_view name, int remaining);
    Result advance(float delta);
    void clear() { entries_ = {}; }
    std::span<const AmmunitionNotice> entries() const { return entries_; }

  private:
    std::array<AmmunitionNotice, 4> entries_;
};
struct FrontendFrame {
    bool replay{}, replay_paused{};
    int replay_selection{2}, replay_camera_mode{5};
    std::span<const AmmunitionNotice> ammunition_notices;
    bool cockpit{};
    bool time_table_visible{};
    bool spectator_is_player{true};
    std::string track_name;
    std::optional<RaceTimeRecords> time_records;
    std::array<std::string, 3> cockpit_weapon_names;
    std::size_t cockpit_character{};
    float steering_fraction{}, viewport_aspect{4.f / 3};
    bool developer_build{};
    std::span<const FrontendRacer> racers;
    std::span<const std::size_t> ranking;
    std::size_t player_index{};
    // Speed is the original cached modulus in metres/second.
    float speed{}, rpm{};
    int gear_index{};
    bool reverse{};
    // No fabricated lap/rank data in the free-driving profile.
    std::optional<FrontendRaceInfo> race_info;
    std::string status_text;
    // Race-loop overlay at004823af, independent of weapon icon brightness.
    bool weapon_lock_warning{};
    std::optional<float> start_countdown;
    std::optional<FrontendEquipmentFrame> equipment;
};
struct FrontendMapSettings {
    Vec3 start;
    float scale{};
    int start_x{}, start_y{}, rotation_degrees{};
    std::array<int, 2> project(Vec3 position, int x = 0, int y = 352) const;
};
} // namespace roadwars
