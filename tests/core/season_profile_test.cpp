#include "game_src/unresolved/season_profile.hpp"
#include "game_src/unresolved/garage_session.hpp"
#include <bit>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace roadwars;
namespace {
void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}
std::uint32_t word(std::span<const std::byte> bytes, std::size_t offset) {
    std::uint32_t result{};
    for (unsigned i = 0; i < 4; ++i)
        result |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
    return result;
}
void put(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 255);
}
} // namespace
int main() {
    try {
        SeasonProfile profile;
        profile.league = "Amateur";
        profile.total_races = 10;
        profile.completed_races = 3;
        profile.player_slot = 4;
        for (std::size_t i = 0; i < profile.racers.size(); ++i) {
            auto& racer = profile.racers[i];
            racer.character = "Character " + std::to_string(i);
            racer.paint = "Paint Job 2";
            racer.cash = 0x12345678 + static_cast<int>(i);
            racer.points = 19 + static_cast<int>(i);
            racer.health = {125.5f, 4.f, 3.f, -1.f, 2.f};
            racer.weapons = {"Machine Gun", "Flame Thrower", "Mine"};
            racer.drivetrain[3] = "BEST";
            racer.pixel_damage.count = 1;
            racer.pixel_damage.records[0] = {3, 0, 42, 51, 0x7c00001f};
            racer.pixel_damage.records[99] = {1, 2, 3, 4, 5};
            racer.texture_damage.count = 0;
            racer.texture_damage.records[99][16] = 0x87654321;
            racer.deformation_damage.count = 4;
            racer.deformation_damage.records[99][5] = 0x80000000;
        }
        std::string error;
        std::vector<std::byte> bytes;
        require(encode_season_profile(profile, bytes, error) == Result::ok, error);
        require(bytes.size() == 70556, "Original fixed profile byte length");
        // Independently calculated from 004a2e82 fwrite sequence, not decoder offsets.
        require(word(bytes, 32) == 10 && word(bytes, 36) == 3 && word(bytes, 40) == 4,
                "Original league/race/player header order");
        require(word(bytes, 76) == 0x12345678 && word(bytes, 80) == 19,
                "Original six-racer cash and points offsets");
        require(word(bytes, 340) == std::bit_cast<std::uint32_t>(125.5f),
                "Original current-health offset");
        require(word(bytes, 584) == 1 && word(bytes, 588) == 3 &&
                    word(bytes, 604) == 0x7c00001f,
                "Original pixel-pair count/stride/packed prior pixels");
        require(word(bytes, 2588) == 0 && word(bytes, 9392) == 4,
                "Original rectangle/deformation history offsets");
        require(word(bytes, 76 + 11752 * 5) == 0x1234567d,
                "Original six-record stride");
        SeasonProfile decoded;
        require(decode_season_profile(bytes, decoded, error) == Result::ok && decoded == profile,
                "All six racers and every inactive history slot round trip");
        const auto unchanged = decoded;
        for (const auto size : {std::size_t{0}, std::size_t{43}, bytes.size() - 1}) {
            require(decode_season_profile(std::span(bytes).first(size), decoded, error) != Result::ok &&
                        decoded == unchanged,
                    "Truncated profile is rejected transactionally");
        }
        auto corrupt = bytes;
        corrupt.push_back(std::byte{});
        require(decode_season_profile(corrupt, decoded, error) != Result::ok,
                "Trailing incompatible profile bytes rejected");
        for (const auto offset : {40u, 584u, 2588u, 9392u}) {
            corrupt = bytes;
            put(corrupt, offset, 0xffffffff);
            require(decode_season_profile(corrupt, decoded, error) != Result::ok && decoded == unchanged,
                    "Invalid player index/history count rejected");
        }
        corrupt = bytes;
        put(corrupt, 340, 0x7fc00000);
        require(decode_season_profile(corrupt, decoded, error) != Result::ok,
                "Nonfinite health rejected");
        auto invalid = profile;
        invalid.league.assign(33, 'x');
        auto original_bytes = bytes;
        require(encode_season_profile(invalid, bytes, error) != Result::ok && bytes == original_bytes,
                "Overlong string does not partially replace output");
        invalid = profile;
        invalid.league.assign(32, 'x');
        require(encode_season_profile(invalid, bytes, error) == Result::ok &&
                    decode_season_profile(bytes, decoded, error) == Result::ok &&
                    decoded.league.size() == 32,
                "Native exactly32 byte fixed string supported");
        GarageVehicleState vehicle;
        vehicle.character = "Animal";
        vehicle.vehicle = "Animal";
        vehicle.cash = 200;
        vehicle.loadout.paint_job = 3;
        vehicle.loadout.drivetrain.push_back({"EXHAUST", "GOOD"});
        vehicle.condition.internal_hp = 55;
        vehicle.condition.armor_hp = {1, 2, 3, 4};
        VehicleDamageVisualState visual;
        VehiclePixelPairMark pair{2, 0, 7, 8, {}};
        pair.previous[0] = {std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255}};
        pair.previous[1] = {std::byte{0}, std::byte{0}, std::byte{255}, std::byte{255}};
        visual.pixel_pairs.push_back(pair);
        visual.deformations.push_back({{1, 2, 3}, {.25f, -.5f, 1}});
        vehicle.visuals = visual;
        auto racer = profile.racers[0];
        require(update_season_racer(vehicle, racer, error) == Result::ok, error);
        require(racer.paint == "Paint Job 3" && racer.points == 19 && racer.cash == 200 &&
                    racer.health == std::array<float, 5>{55, 1, 2, 3, 4} &&
                    racer.drivetrain[3] == "GOOD" && racer.weapons[0] == "NONE",
                "Garage update keeps standings and native equipment/health order");
        require(racer.pixel_damage.records[0][4] == 0x001f7c00 &&
                    racer.pixel_damage.records[99] == profile.racers[0].pixel_damage.records[99] &&
                    racer.deformation_damage.records[0][4] ==
                        std::bit_cast<std::uint32_t>(-.5f),
                "Native1555 packed pixels, dent floats and inactive slots retained");
        require(valid_season_profile_name("My Season") &&
                    !valid_season_profile_name("../escape") &&
                    !valid_season_profile_name("bad:name") && !valid_season_profile_name(""),
                "Save path segments validated");
        std::cout << "Season profile layout, boundary and garage transfer contracts passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
