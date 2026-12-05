#include "game_src/unresolved/season_profile.hpp"
#include "game_src/unresolved/garage_session.hpp"
#include "game_src/unresolved/vehicle_dynamics.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace roadwars {
namespace {
constexpr std::array<std::string_view, 7> kCategories{
    "AIR FILTER", "CAM SHAFT", "CYLINDER HEADS", "EXHAUST", "INTAKE MANIFOLD",
    "SUPER CHARGER", "NITROUS BOOST"};
bool none(std::string_view text) {
    return text.empty() || ResourceStore::canonical(text) == "NONE";
}
bool safe_segment(std::string_view text) {
    return !text.empty() && text != "." && text != ".." &&
           text.find_first_of("/\\:") == std::string_view::npos;
}
std::int32_t signed_word(std::uint32_t word) { return std::bit_cast<std::int32_t>(word); }
std::uint32_t unsigned_word(std::int32_t word) { return std::bit_cast<std::uint32_t>(word); }
std::uint16_t native_pixel(const std::array<std::byte, 4>& rgba) {
    return static_cast<std::uint16_t>((std::to_integer<unsigned>(rgba[0]) >> 3) << 10 |
                                      (std::to_integer<unsigned>(rgba[1]) >> 3) << 5 |
                                      (std::to_integer<unsigned>(rgba[2]) >> 3));
}
} // namespace

// Load subset of 004a33fd: equipment factories precede health and damage restoration.
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a33fd
Result season_garage_state(ResourceStore& resources, const SeasonRacerProfile& profile,
                           GarageVehicleState& output, std::string& error) {
    if (!safe_segment(profile.character) || profile.cash < 0 ||
        profile.pixel_damage.count > 100 || profile.texture_damage.count > 100 ||
        profile.deformation_damage.count > 4) {
        error = "Invalid saved vehicle identity or damage history";
        return Result::invalid_argument;
    }
    GarageVehicleState state;
    state.character = profile.character;
    state.cash = profile.cash;
    Configuration config;
    if (config.load(resources, "Characters/" + state.character + "/Data.ini") != Result::ok ||
        !safe_segment(state.vehicle = config.value("INFO", "VEHICLE"))) {
        error = "Saved character vehicle configuration unavailable";
        return Result::not_found;
    }
    state.loadout.paint_job = 0;
    if (!profile.paint.empty()) {
        const auto paint = ResourceStore::canonical(profile.paint);
        bool found{};
        for (int i = 1; i <= 6; ++i)
            if (paint == "PAINT JOB " + std::to_string(i)) {
                state.loadout.paint_job = i;
                found = true;
            }
        if (!found) {
            error = "Unknown saved vehicle paint name";
            return Result::invalid_argument;
        }
    }
    if (!safe_segment(profile.tire_type) || !safe_segment(profile.tire_quality) ||
        !safe_segment(profile.armor_type) || !safe_segment(profile.armor_quality)) {
        error = "Invalid saved equipment resource name";
        return Result::invalid_argument;
    }
    state.loadout.tires = {profile.tire_type, profile.tire_quality};
    state.loadout.armor = {profile.armor_type, profile.armor_quality};
    std::vector<std::pair<std::string, std::string>> drivetrain;
    for (std::size_t i = 0; i < kCategories.size(); ++i)
        if (!none(profile.drivetrain[i])) {
            state.loadout.drivetrain.push_back({std::string(kCategories[i]), profile.drivetrain[i]});
            drivetrain.emplace_back(kCategories[i], profile.drivetrain[i]);
        }
    constexpr std::array<std::string_view, 3> kSlots{"FRONT", "SIDE", "REAR"};
    float ammunition_scalar{1};
    if (std::any_of(profile.weapons.begin(), profile.weapons.end(),
                    [](const auto& weapon) { return !none(weapon); })) {
        if (config.load(resources, "Cars/" + state.vehicle + "/Data/Data.ini") != Result::ok ||
            config.number("AMMO", "AMMOCAPACITYSCALAR", ammunition_scalar) != Result::ok ||
            !std::isfinite(ammunition_scalar) || ammunition_scalar < 0) {
            error = "Saved vehicle ammunition capacity unavailable";
            return Result::invalid_argument;
        }
    }
    for (std::size_t i = 0; i < kSlots.size(); ++i) {
        if (none(profile.weapons[i]))
            continue;
        if (!safe_segment(profile.weapons[i])) {
            error = "Invalid saved weapon resource name";
            return Result::invalid_argument;
        }
        state.loadout.weapons[i] = profile.weapons[i];
        if (config.load(resources, "Cars/Shared/Weapons/" + std::string(kSlots[i]) + "/" +
                                       profile.weapons[i] + "/Data.ini") != Result::ok) {
            error = "Saved weapon configuration unavailable";
            return Result::not_found;
        }
        float ammunition{};
        if (!config.value("PRICE", "DEFAULTAMMO").empty() &&
            (config.number("PRICE", "DEFAULTAMMO", ammunition) != Result::ok ||
             !std::isfinite(ammunition) || ammunition < 0 ||
             static_cast<double>(ammunition) > std::numeric_limits<std::int32_t>::max())) {
            error = "Invalid saved weapon ammunition configuration";
            return Result::invalid_argument;
        }
        const double capacity = static_cast<double>(ammunition) * ammunition_scalar;
        if (capacity > std::numeric_limits<std::int32_t>::max()) {
            error = "Saved vehicle ammunition capacity overflow";
            return Result::invalid_argument;
        }
        state.weapon_ammunition[i] = static_cast<std::int32_t>(capacity);
    }
    if (load_vehicle_equipment_effects(resources, state.character, state.vehicle,
                                      profile.armor_type, profile.armor_quality, drivetrain,
                                      state.loadout.weapons[0], state.condition, error) != Result::ok)
        return Result::unavailable;
    for (const auto health : profile.health)
        if (!std::isfinite(health)) {
            error = "Invalid saved vehicle health";
            return Result::invalid_argument;
        }
    state.condition.internal_hp = profile.health[0];
    std::copy_n(profile.health.begin() + 1, 4, state.condition.armor_hp.begin());
    VehicleParameters metrics;
    if (load_vehicle_metrics(resources, state.vehicle, metrics, error) != Result::ok)
        return Result::unavailable;
    metrics.tires = state.loadout.tires;
    if (load_vehicle_geometry(resources, state.vehicle, metrics, error) != Result::ok)
        return Result::unavailable;
    state.body_width = metrics.width;
    state.body_length = metrics.length;
    VehicleDamageVisuals visuals;
    if (visuals.load(resources, state.vehicle, state.loadout.paint_job, error) != Result::ok)
        return Result::unavailable;
    auto snapshot = visuals.capture_state();
    for (std::size_t i = 0; i < profile.pixel_damage.count; ++i) {
        const auto& row = profile.pixel_damage.records[i];
        snapshot.pixel_pairs.push_back({row[0], signed_word(row[1]), signed_word(row[2]),
                                        signed_word(row[3]), {}});
    }
    for (std::size_t i = 0; i < profile.texture_damage.count; ++i) {
        const auto& row = profile.texture_damage.records[i];
        VehicleTextureMark mark;
        if (row[0] != 0xffffffffu)
            mark.side = row[0];
        for (std::size_t r = 0; r < 4; ++r)
            mark.rectangles[r] = {signed_word(row[1 + r * 4]), signed_word(row[2 + r * 4]),
                                   signed_word(row[3 + r * 4]), signed_word(row[4 + r * 4])};
        snapshot.marks.push_back(mark);
    }
    for (std::size_t i = 0; i < profile.deformation_damage.count; ++i) {
        const auto& row = profile.deformation_damage.records[i];
        snapshot.deformations.push_back({{std::bit_cast<float>(row[0]), std::bit_cast<float>(row[1]),
                                          std::bit_cast<float>(row[2])},
                                         {std::bit_cast<float>(row[3]), std::bit_cast<float>(row[4]),
                                          std::bit_cast<float>(row[5])}});
    }
    // The original load replays the marks and recaptures prior pixels on the loaded paint.
    if (visuals.repaint_damage_from(snapshot) != Result::ok) {
        error = "Invalid saved vehicle visual damage history";
        return Result::invalid_argument;
    }
    state.visuals = visuals.capture_state();
    output = std::move(state);
    error.clear();
    return Result::ok;
}

// Save subset of 004a2e82. Magazine counts are deliberately absent from the native file.
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a2e82
Result update_season_racer(const GarageVehicleState& state, SeasonRacerProfile& output,
                           std::string& error) {
    if (state.loadout.paint_job < 0 || state.loadout.paint_job > 6 || state.cash < 0) {
        error = "Invalid vehicle state for season profile";
        return Result::invalid_argument;
    }
    auto profile = output;
    profile.character = state.character;
    profile.cash = state.cash;
    profile.paint = state.loadout.paint_job ? "Paint Job " + std::to_string(state.loadout.paint_job)
                                           : "";
    profile.tire_type = state.loadout.tires.type;
    profile.tire_quality = state.loadout.tires.quality;
    profile.armor_type = none(state.loadout.armor.type) ? "NONE" : state.loadout.armor.type;
    profile.armor_quality = none(state.loadout.armor.quality) ? "NONE" : state.loadout.armor.quality;
    for (std::size_t i = 0; i < profile.weapons.size(); ++i)
        profile.weapons[i] = none(state.loadout.weapons[i]) ? "NONE" : state.loadout.weapons[i];
    profile.drivetrain.fill("");
    for (const auto& item : state.loadout.drivetrain) {
        const auto name = ResourceStore::canonical(item.type);
        const auto found = std::find(kCategories.begin(), kCategories.end(), name);
        if (found == kCategories.end()) {
            error = "Unknown drivetrain category in season profile";
            return Result::invalid_argument;
        }
        profile.drivetrain[static_cast<std::size_t>(found - kCategories.begin())] = item.quality;
    }
    profile.health[0] = state.condition.internal_hp;
    std::copy(state.condition.armor_hp.begin(), state.condition.armor_hp.end(),
              profile.health.begin() + 1);
    if (state.visuals) {
        const auto& snapshot = *state.visuals;
        if (snapshot.pixel_pairs.size() > 100 || snapshot.marks.size() > 100 ||
            snapshot.deformations.size() > 4) {
            error = "Vehicle damage history exceeds native profile capacity";
            return Result::invalid_argument;
        }
        profile.pixel_damage.count = static_cast<std::uint32_t>(snapshot.pixel_pairs.size());
        profile.texture_damage.count = static_cast<std::uint32_t>(snapshot.marks.size());
        profile.deformation_damage.count = static_cast<std::uint32_t>(snapshot.deformations.size());
        for (std::size_t i = 0; i < snapshot.pixel_pairs.size(); ++i) {
            const auto& pair = snapshot.pixel_pairs[i];
            profile.pixel_damage.records[i] = {
                pair.side, unsigned_word(pair.type), unsigned_word(pair.x), unsigned_word(pair.y),
                static_cast<std::uint32_t>(native_pixel(pair.previous[0])) |
                    (static_cast<std::uint32_t>(native_pixel(pair.previous[1])) << 16)};
        }
        for (std::size_t i = 0; i < snapshot.marks.size(); ++i) {
            const auto& mark = snapshot.marks[i];
            auto& row = profile.texture_damage.records[i];
            row[0] = mark.side.value_or(0xffffffffu);
            for (std::size_t r = 0; r < 4; ++r) {
                row[1 + r * 4] = unsigned_word(mark.rectangles[r].left);
                row[2 + r * 4] = unsigned_word(mark.rectangles[r].top);
                row[3 + r * 4] = unsigned_word(mark.rectangles[r].right);
                row[4 + r * 4] = unsigned_word(mark.rectangles[r].bottom);
            }
        }
        for (std::size_t i = 0; i < snapshot.deformations.size(); ++i) {
            const auto& dent = snapshot.deformations[i];
            profile.deformation_damage.records[i] = {
                std::bit_cast<std::uint32_t>(dent.local_point.x),
                std::bit_cast<std::uint32_t>(dent.local_point.y),
                std::bit_cast<std::uint32_t>(dent.local_point.z),
                std::bit_cast<std::uint32_t>(dent.displacement.x),
                std::bit_cast<std::uint32_t>(dent.displacement.y),
                std::bit_cast<std::uint32_t>(dent.displacement.z)};
        }
    }
    for (const auto health : profile.health)
        if (!std::isfinite(health)) {
            error = "Invalid vehicle health in season profile";
            return Result::invalid_argument;
        }
    output = std::move(profile);
    error.clear();
    return Result::ok;
}
} // namespace roadwars
