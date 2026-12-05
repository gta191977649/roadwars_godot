#include "game_src/unresolved/season_profile.hpp"
#include <algorithm>
#include <bit>
#include <cmath>

namespace roadwars {
namespace {
struct Reader {
    std::span<const std::byte> bytes;
    std::size_t offset{};
    std::uint32_t word() {
        std::uint32_t value{};
        for (unsigned i = 0; i < 4; ++i)
            value |= std::to_integer<std::uint32_t>(bytes[offset++]) << (8 * i);
        return value;
    }
    std::string text() {
        std::string value;
        for (std::size_t i = 0; i < 32; ++i) {
            const char c = static_cast<char>(bytes[offset + i]);
            if (c == '\0')
                break;
            value += c;
        }
        offset += 32;
        return value;
    }
    template <std::size_t N> void history(SeasonDamageHistory<N>& value) {
        value.count = word();
        for (auto& row : value.records)
            for (auto& field : row)
                field = word();
    }
};
struct Writer {
    std::vector<std::byte> bytes;
    void word(std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i)
            bytes.push_back(static_cast<std::byte>((value >> (8 * i)) & 255));
    }
    void text(std::string_view value) {
        for (std::size_t i = 0; i < 32; ++i)
            bytes.push_back(i < value.size() ? static_cast<std::byte>(value[i]) : std::byte{});
    }
    template <std::size_t N> void history(const SeasonDamageHistory<N>& value) {
        word(value.count);
        for (const auto& row : value.records)
            for (const auto field : row)
                word(field);
    }
};
bool text_valid(std::string_view value) {
    return value.size() <= 32 && value.find('\0') == std::string_view::npos;
}
bool valid(const SeasonProfile& profile) {
    if (!text_valid(profile.league) || profile.league.empty() || profile.total_races < 0 ||
        profile.completed_races < 0 || profile.completed_races > profile.total_races ||
        profile.player_slot < 0 || profile.player_slot >= 6)
        return false;
    for (const auto& racer : profile.racers) {
        if (!text_valid(racer.character) || !text_valid(racer.paint) ||
            !text_valid(racer.tire_type) || !text_valid(racer.tire_quality) ||
            !text_valid(racer.armor_type) || !text_valid(racer.armor_quality) ||
            racer.cash < 0 || racer.pixel_damage.count > 100 || racer.texture_damage.count > 100 ||
            racer.deformation_damage.count > 100)
            return false;
        for (const auto& weapon : racer.weapons)
            if (!text_valid(weapon))
                return false;
        for (const auto& quality : racer.drivetrain)
            if (!text_valid(quality))
                return false;
        for (const auto health : racer.health)
            if (!std::isfinite(health))
                return false;
    }
    return true;
}
} // namespace

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a33fd
Result decode_season_profile(std::span<const std::byte> bytes, SeasonProfile& output,
                             std::string& error) {
    if (bytes.size() != kSeasonProfileSize) {
        error = "Invalid season profile byte length";
        return Result::invalid_argument;
    }
    Reader reader{bytes};
    SeasonProfile profile;
    profile.league = reader.text();
    profile.total_races = std::bit_cast<std::int32_t>(reader.word());
    profile.completed_races = std::bit_cast<std::int32_t>(reader.word());
    profile.player_slot = std::bit_cast<std::int32_t>(reader.word());
    for (auto& racer : profile.racers) {
        racer.character = reader.text();
        racer.cash = std::bit_cast<std::int32_t>(reader.word());
        racer.points = std::bit_cast<std::int32_t>(reader.word());
        racer.paint = reader.text();
        racer.tire_type = reader.text();
        racer.tire_quality = reader.text();
        racer.armor_type = reader.text();
        racer.armor_quality = reader.text();
        for (auto& weapon : racer.weapons)
            weapon = reader.text();
        for (auto& health : racer.health)
            health = std::bit_cast<float>(reader.word());
        for (auto& quality : racer.drivetrain)
            quality = reader.text();
        reader.history(racer.pixel_damage);
        reader.history(racer.texture_damage);
        reader.history(racer.deformation_damage);
    }
    if (!valid(profile)) {
        error = "Invalid season profile state or damage-history count";
        return Result::invalid_argument;
    }
    output = std::move(profile);
    error.clear();
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a2e00
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a2e82
Result encode_season_profile(const SeasonProfile& profile, std::vector<std::byte>& output,
                             std::string& error) {
    if (!valid(profile)) {
        error = "Invalid season profile state or string length";
        return Result::invalid_argument;
    }
    Writer writer;
    writer.bytes.reserve(kSeasonProfileSize);
    writer.text(profile.league);
    writer.word(std::bit_cast<std::uint32_t>(profile.total_races));
    writer.word(std::bit_cast<std::uint32_t>(profile.completed_races));
    writer.word(std::bit_cast<std::uint32_t>(profile.player_slot));
    for (const auto& racer : profile.racers) {
        writer.text(racer.character);
        writer.word(std::bit_cast<std::uint32_t>(racer.cash));
        writer.word(std::bit_cast<std::uint32_t>(racer.points));
        writer.text(racer.paint);
        writer.text(racer.tire_type);
        writer.text(racer.tire_quality);
        writer.text(racer.armor_type);
        writer.text(racer.armor_quality);
        for (const auto& weapon : racer.weapons)
            writer.text(weapon);
        for (const auto health : racer.health)
            writer.word(std::bit_cast<std::uint32_t>(health));
        for (const auto& quality : racer.drivetrain)
            writer.text(quality);
        writer.history(racer.pixel_damage);
        writer.history(racer.texture_damage);
        writer.history(racer.deformation_damage);
    }
    output = std::move(writer.bytes);
    error.clear();
    return Result::ok;
}

bool valid_season_profile_name(std::string_view name) {
    if (name.empty() || name.size() > 31 || name == "." || name == ".." ||
        name.back() == '.' || name.back() == ' ')
        return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return c >= 32 && c != 127 && std::string_view("/\\:*?\"<>|").find(c) ==
                                            std::string_view::npos;
    });
}
} // namespace roadwars
