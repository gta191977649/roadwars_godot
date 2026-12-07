#include "platform/godot/presentation/race_frontend.hpp"
#include "platform/godot/presentation/cockpit_frontend.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace roadwars {
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e14dc
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e183d
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e1890
Result HudBitmapFont::decode(const Bitmap& bitmap, std::span<const unsigned char> alphabet) {
    glyphs_ = {};
    height_ = space_width_ = 0;
    if (!bitmap.width || !bitmap.height || bitmap.width > 4096 || bitmap.height > 4096 ||
        bitmap.rgba.size() != static_cast<std::size_t>(bitmap.width) * bitmap.height * 4 ||
        alphabet.empty())
        return Result::invalid_argument;
    const int width = static_cast<int>(bitmap.width), height = static_cast<int>(bitmap.height);
    const auto ink = [&](int x, int y) {
        const auto pixel = (static_cast<std::size_t>(y) * width + x) * 4;
        return std::to_integer<unsigned>(bitmap.rgba[pixel]) >= 8 ||
               std::to_integer<unsigned>(bitmap.rgba[pixel + 1]) >= 8 ||
               std::to_integer<unsigned>(bitmap.rgba[pixel + 2]) >= 8;
    };
    const auto empty_row = [&](int y) {
        for (int x = 0; x < width; ++x)
            if (ink(x, y))
                return false;
        return true;
    };
    while (height_ < height && !empty_row(height_))
        ++height_;
    if (!height_ || height_ == height)
        return Result::invalid_argument;
    int x = 0, y = 0;
    for (auto character : alphabet) {
        if (y + height_ > height)
            return Result::invalid_argument;
        const int start = x;
        const auto empty_column = [&](int column) {
            for (int row = y; row < y + height_; ++row)
                if (ink(column, row))
                    return false;
            return true;
        };
        while (x < width && !empty_column(x))
            ++x;
        if (x == width || x == start)
            return Result::invalid_argument;
        glyphs_[character] = {start, y, x - start, height_};
        ++x;
        if (x >= width || empty_column(x)) {
            x = 0;
            while (y < height && !empty_row(y))
                ++y;
            ++y;
        }
    }
    space_width_ = glyphs_[alphabet.front()].width / 2 + 1;
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048ace2
std::array<int, 2> FrontendMapSettings::project(Vec3 position, int x, int y) const {
    const float dx = (position.x - start.x) * scale;
    const float dz = (position.z - start.z) * scale;
    float px{}, py{};
    switch (rotation_degrees) {
    case 90:
        px = -dz;
        py = -dx;
        break;
    case -90:
        px = dz;
        py = dx;
        break;
    case 180:
        px = dx;
        py = -dz;
        break;
    default:
        px = -dx;
        py = dz;
        break;
    }
    return {static_cast<int>(static_cast<float>(x + start_x) + px + 0.5f),
            static_cast<int>(static_cast<float>(y + start_y) + py + 0.5f)};
}
RaceFrontend::RaceFrontend(SceneState& renderer)
    : state_(renderer), cockpit_(std::make_unique<CockpitFrontend>(renderer)) {}
RaceFrontend::~RaceFrontend() { stop(); }
void RaceFrontend::stop() {
    fade_remaining_ = 0;
    transition_opacity_ = 0;
    cockpit_->stop();
    equipment_loaded_ = false;
    if (loaded_ || !textures_.empty())
        state_.ui_images({});
    for (auto texture : textures_)
        state_.erase_texture(texture);
    textures_.clear();
    commands_.clear();
    dots_.clear();
    portraits_.clear();
    loaded_ = false;
}
Result RaceFrontend::load_sprite(ResourceStore& resources, const std::string& path, Sprite& sprite,
                                 Bitmap* decoded) {
    std::vector<std::byte> bytes;
    Bitmap bitmap, alpha;
    auto result = resources.read(path, bytes);
    if (result != Result::ok)
        return result;
    if ((result = decode_bitmap(bytes, bitmap)) != Result::ok)
        return result;
    if (decoded)
        *decoded = bitmap;
    const auto alpha_path = original_alpha_path(path);
    if (!alpha_path.empty()) {
        if ((result = resources.read(alpha_path, bytes)) != Result::ok)
            return result;
        if ((result = decode_bitmap(bytes, alpha)) != Result::ok)
            return result;
    }
    TextureTransparency transparency;
    result =
        prepare_original_texture(path, bitmap, transparency, alpha_path.empty() ? nullptr : &alpha);
    if (result != Result::ok)
        return result;
    sprite = {state_.define_texture(bitmap.width, bitmap.height, bitmap.rgba),
              static_cast<int>(bitmap.width), static_cast<int>(bitmap.height)};
    if (!sprite.texture.value)
        return Result::unavailable;
    textures_.push_back(sprite.texture);
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00487940
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00487fbe
Result RaceFrontend::load(ResourceStore& resources, std::string_view track, Vec3 start,
                          std::span<const std::string> characters, std::string& error) {
    stop();
    const auto fail = [&](Result result, const std::string& detail) {
        error = "Race frontend: " + detail;
        stop();
        return result;
    };
    if (characters.empty() || characters.size() > 6)
        return fail(Result::invalid_argument, "expected one to six characters");
    Configuration options, world;
    if (options.load(resources, "RaceInterface/Options.ini") != Result::ok ||
        world.load(resources, "Tracks/" + std::string(track) + "/World/Data.txt") != Result::ok)
        return fail(Result::not_found, "original configuration missing");
    float speed{}, map{}, lap{}, scale{}, sx{}, sy{}, rotation{};
    if (options.number("DATA", "SPEEDOMETER", speed) != Result::ok ||
        options.number("DATA", "TRACKMAP", map) != Result::ok ||
        options.number("DATA", "LAPUPDATE", lap) != Result::ok ||
        world.number("DATA", "TRACKTO2DMAPSCALE", scale) != Result::ok ||
        world.number("DATA", "START1_2DMAPX", sx) != Result::ok ||
        world.number("DATA", "START1_2DMAPY", sy) != Result::ok ||
        world.number("DATA", "MAPROTATIONDEGREES", rotation) != Result::ok)
        return fail(Result::invalid_argument, "original HUD/map fields missing");
    for (float value : {speed, map, lap, scale, sx, sy, rotation, start.x, start.z})
        if (!std::isfinite(value) || std::abs(value) > 1000000)
            return fail(Result::invalid_argument, "invalid HUD/map field");
    if (scale <= 0 || scale > 1000)
        return fail(Result::invalid_argument, "invalid map scale");
    speedometer_ = speed != 0;
    track_map_ = map != 0;
    lap_update_ = lap != 0;
    map_ = {start, scale, static_cast<int>(sx), static_cast<int>(sy), static_cast<int>(rotation)};
    const std::array<std::byte, 4> black{std::byte{0}, std::byte{0}, std::byte{0}, std::byte{255}};
    fade_pixel_ = {state_.define_texture(1, 1, black), 1, 1};
    if (!fade_pixel_.texture.value)
        return fail(Result::unavailable, "race fade texture upload failed");
    textures_.push_back(fade_pixel_.texture);
    const std::array<std::pair<std::string, Sprite*>, 10> assets{
        {{"RaceInterface/16GlassBackground.bmp", &glass_},
         {"RaceInterface/xxSpeedOMeter.bmp", &meter_},
         {"RaceInterface/16SpeedOMeterNeedle.bmp", &needle_},
         {"Tracks/" + std::string(track) + "/Map/16Map.bmp", &map_texture_},
         {"RaceInterface/16MapDotBorder.bmp", &border_},
         {"RaceInterface/16MapEliminated.bmp", &eliminated_},
         {"RaceInterface/16MapFinished.bmp", &finished_},
         {"Fonts/16Font1.bmp", &font_texture_},
         {"Fonts/16321go.bmp", &countdown_texture_},
         {"Replay/Interface/16Base.bmp", &replay_base_}}};
    Bitmap font_bitmap, countdown_bitmap;
    for (const auto& [path, sprite] : assets) {
        const auto result = load_sprite(resources, path, *sprite,
                                        sprite == &font_texture_        ? &font_bitmap
                                        : sprite == &countdown_texture_ ? &countdown_bitmap
                                                                        : nullptr);
        if (result != Result::ok)
            return fail(result, path);
    }
    // First 39 characters of the original alphabet at 0061a0c8. Extended localized
    // glyphs are not required by this numeric/English free-driving presentation.
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ',0123456789/";
    if (font_.decode(font_bitmap, {reinterpret_cast<const unsigned char*>(alphabet.data()),
                                   alphabet.size()}) != Result::ok)
        return fail(Result::invalid_argument, "invalid original font atlas");
    // 00487fbe, alphabet321G at0061a13c: G selects the complete GO artwork.
    constexpr std::array<unsigned char, 4> countdown_alphabet{'3', '2', '1', 'G'};
    if (countdown_font_.decode(countdown_bitmap, countdown_alphabet) != Result::ok)
        return fail(Result::invalid_argument, "invalid original countdown atlas");
    for (const auto& character : characters) {
        Sprite dot, portrait;
        for (const auto& [name, sprite] : std::array<std::pair<const char*, Sprite*>, 2>{
                 {{"16MapDot.bmp", &dot}, {"16MapPortrait.bmp", &portrait}}}) {
            const auto path = "Characters/" + character + "/" + name;
            const auto result = load_sprite(resources, path, *sprite);
            if (result != Result::ok)
                return fail(result, path);
        }
        dots_.push_back(dot);
        portraits_.push_back(portrait);
    }
    if (cockpit_->load(resources, track, characters, error) != Result::ok) {
        stop();
        return Result::unavailable;
    }
    visible_ = loaded_ = true;
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e2490
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e2ac6
void RaceFrontend::sprite(const Sprite& sprite, HudRect rect, float alpha, float tint,
                          float degrees, std::array<float, 2> pivot) {
    UiImage quad;
    quad.texture = sprite.texture;
    quad.layout = layout_;
    quad.rect = {float(rect.x), float(rect.y), float(rect.width), float(rect.height)};
    quad.top = quad.bottom = {tint, tint, tint, alpha};
    quad.rotation_degrees = degrees;
    quad.pivot = pivot;
    commands_.push_back(quad);
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e0a26
void RaceFrontend::text(int x, int y, std::string_view value, bool countdown) {
    const auto& font = countdown ? countdown_font_ : font_;
    const auto& texture = countdown ? countdown_texture_ : font_texture_;
    for (unsigned char character : value) {
        if (character == ' ') {
            x += font.space_width();
            continue;
        }
        const auto& glyph = font.glyph(character);
        if (!glyph.width)
            continue;
        sprite(texture, {x, y, glyph.width, glyph.height});
        auto& quad = commands_.back();
        const float u = static_cast<float>(glyph.x) / texture.width;
        const float v = 1 - static_cast<float>(glyph.y) / texture.height;
        const float right = static_cast<float>(glyph.x + glyph.width) / texture.width;
        const float bottom = 1 - static_cast<float>(glyph.y + glyph.height) / texture.height;
        quad.atlas = {u, v, right, bottom};
        quad.top[3] = 178.f / 255;
        quad.bottom[3] = 102.f / 255;
        x += glyph.width + 2;
    }
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048b37d
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048be66
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048b648
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048b7b4
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048b120
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048cf43
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e13f7
Result RaceFrontend::update(const FrontendFrame& frame) {
    commands_.clear();
    layout_ = UiLayout::center;
    if (!loaded_)
        return Result::unavailable;
    if (frame.start_countdown &&
        (!std::isfinite(*frame.start_countdown) || *frame.start_countdown < 0))
        return Result::invalid_argument;
    if (frame.racers.empty() || frame.racers.size() > 6 ||
        frame.player_index >= frame.racers.size() || !std::isfinite(frame.speed) ||
        !std::isfinite(frame.rpm) || frame.gear_index < 0 || frame.gear_index > 6)
        return Result::invalid_argument;
    for (const auto& racer : frame.racers)
        if (racer.character_index >= dots_.size() || !std::isfinite(racer.position.x) ||
            !std::isfinite(racer.position.z) || std::abs(racer.position.x) > 1000000 ||
            std::abs(racer.position.z) > 1000000 ||
            std::abs((racer.position.x - map_.start.x) * map_.scale) > 100000000 ||
            std::abs((racer.position.z - map_.start.z) * map_.scale) > 100000000)
            return Result::invalid_argument;
    const auto& player = frame.racers[frame.player_index];
    if (frame.replay) {
        layout_ = UiLayout::bottom_center;
        // RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0048e9e7
        const auto region = [&](HudRect destination, int x, int y, int w, int h, float alpha) {
            sprite(replay_base_, destination, alpha);
            auto& q = commands_.back();
            const float l = static_cast<float>(x) / replay_base_.width;
            const float t = 1 - static_cast<float>(y) / replay_base_.height;
            const float r = static_cast<float>(x + w) / replay_base_.width;
            const float b = 1 - static_cast<float>(y + h) / replay_base_.height;
            q.atlas = {l, t, r, b};
        };
        region({192, 430, 256, 39}, 0, 0, 128, 19, .3f);
        for (int i = 0; i < 7; ++i) {
            int row = 0;
            if (i == 2)
                row = frame.replay_paused ? 0 : 1;
            if (i == 6)
                row = frame.replay_camera_mode == 4   ? 0
                      : frame.replay_camera_mode == 1 ? 1
                      : frame.replay_camera_mode == 2 ? 2
                      : frame.replay_camera_mode == 3 ? 3
                                                      : 4;
            region({202 + i * 34, 438, 34, 28}, i * 17, 21 + row * 14, 17, 14,
                   frame.replay_selection == i ? .9f : .3f);
        }
        return submit();
    }
    if (frame.cockpit && visible_) {
        const auto result =
            cockpit_->draw(frame.cockpit_character, frame.steering_fraction, frame.rpm, frame.speed,
                           frame.gear_index, frame.reverse, frame.viewport_aspect, commands_,
                           !frame.equipment || frame.equipment->selected_item == 0);
        if (result != Result::ok)
            return result;
        const auto equipment = frame.equipment.value_or(FrontendEquipmentFrame{});
        if (cockpit_->draw_readouts(frame.cockpit_character, frame.cockpit_weapon_names,
                                    equipment.ammunition, equipment.present,
                                    commands_) != Result::ok)
            return Result::unavailable;
    }
    if (visible_ && frame.weapon_lock_warning && !player.eliminated) {
        layout_ = UiLayout::top_center;
        // 004823af..00482446: original English localization key006196e4.
        // The native anchor is300 (0x12c), rather than the other HUD labels'320.
        constexpr std::string_view label = "WEAPONS LOCKED";
        int width = -2;
        for (unsigned char character : label)
            width += (character == ' ' ? font_.space_width() : font_.glyph(character).width + 2);
        const auto first = commands_.size();
        text(300 - width / 2, 5, label);
        for (auto i = first; i < commands_.size(); ++i) {
            commands_[i].top = {1, 0, 0, 102.f / 255};
            commands_[i].bottom = {1, 1, 0, 102.f / 255};
        }
    }
    layout_ = UiLayout::center;
    if (!visible_)
        return submit();
    const bool terminal = player.eliminated || player.finished;
    // RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00489fbb
    if (terminal && frame.time_table_visible && !frame.cockpit && frame.race_info) {
        const auto uppercase = [](std::string value) {
            std::transform(value.begin(), value.end(), value.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return value;
        };
        sprite(glass_, {7, 5, 626, font_.height() + 31}, .6f);
        text(10, 10, uppercase(frame.track_name));
        if (frame.time_records) {
            for (const auto& [x, record] : {std::pair{320, &frame.time_records->best_lap},
                                            std::pair{500, &frame.time_records->best_total}}) {
                text(x, 10, format_race_time(record->seconds));
                if (record->seconds != 0) {
                    const auto owner_text = [&](int y, const std::string& value) {
                        const auto first = commands_.size();
                        text(x, y, uppercase(value));
                        for (auto i = first; i < commands_.size(); ++i) {
                            auto& q = commands_[i];
                            q.rect.x = x + (q.rect.x - x) * .5f;
                            q.rect.width *= .5f;
                            q.rect.height *= .5f;
                        }
                    };
                    owner_text(23 + font_.height() / 2, record->character);
                    owner_text(21 + (font_.height() / 2 + 2) * 2, record->user);
                }
            }
        }
        const int header_y = 41 + font_.height();
        for (const auto& [x, label] : {std::pair{80, std::string_view{"NAME"}},
                                       std::pair{320, std::string_view{"BEST LAP"}},
                                       std::pair{500, std::string_view{"TOTAL"}}}) {
            int width = -2;
            for (unsigned char c : label)
                width += c == ' ' ? font_.space_width() : font_.glyph(c).width + 2;
            sprite(glass_, {x - 3, header_y - 3, width + 6, font_.height() + 6}, .6f);
            text(x, header_y, label);
        }
        if (!frame.ranking.empty() && frame.ranking.size() != frame.racers.size())
            return Result::invalid_argument;
        for (std::size_t row = 0; row < frame.racers.size(); ++row) {
            const auto index = frame.ranking.empty() ? row : frame.ranking[row];
            if (index >= frame.racers.size())
                return Result::invalid_argument;
            const auto& racer = frame.racers[index];
            RaceLapSummary times;
            if (race_lap_summary(racer, frame.race_info->total_laps, times) != Result::ok)
                return Result::invalid_argument;
            const int y = 31 + static_cast<int>(row + 2) * (font_.height() + 10);
            if (index == frame.player_index)
                sprite(glass_, {7, y - 3, 623, font_.height() + 6}, .6f);
            constexpr std::array<std::string_view, 6> ranks{"1ST", "2ND", "3RD", "4TH", "5TH", "6TH"};
            text(10, y, ranks[row]);
            std::string name = racer.name;
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            text(80, y, name);
            text(320, y, times.best_dnf ? "DNF" : format_race_time(times.best_lap));
            text(500, y, times.total_dnf ? "DNF" : format_race_time(times.total));
        }
    }
    if (!terminal && frame.start_countdown && *frame.start_countdown > 0) {
        const float remaining = *frame.start_countdown;
        const int digit = static_cast<int>(remaining);
        if (digit < 4) {
            const std::string value = digit == 0 ? "G" : std::to_string(digit);
            const float fraction = remaining - digit;
            const float scale = 2 * (1 - fraction);
            const auto first = commands_.size();
            text(0, 0, value, true);
            float width = 0;
            for (unsigned char character : value)
                width += countdown_font_.glyph(character).width + 2;
            width -= 2;
            for (auto index = first; index < commands_.size(); ++index) {
                auto& quad = commands_[index];
                quad.transform_layout(320 - width * .5f * scale,
                    240 - countdown_font_.height() * .5f * scale, scale, scale);
                quad.top = quad.bottom = {1, 1, 1, std::floor(fraction * 255) / 255};
            }
        }
        if (remaining >= 3)
            return submit();
    }
    if (!terminal && speedometer_ && !frame.cockpit) {
        layout_ = UiLayout::bottom_right;
        const auto mph = frame.speed * 2.236997365951538f;
        if (!std::isfinite(mph) || static_cast<double>(mph) > std::numeric_limits<int>::max() ||
            static_cast<double>(mph) < std::numeric_limits<int>::min())
            return Result::invalid_argument;
        sprite(meter_, {512, 352, meter_.width, meter_.height});
        text(583, 425, std::to_string(static_cast<int>(mph)));
        sprite(needle_, {546, 398, needle_.width, needle_.height}, 1, 1,
               (frame.rpm / 8000.0f) * 165.0f + 60.0f, {577, 418});
        constexpr std::array<std::string_view, 7> gears{"1ST", "2ND", "3RD", "4TH",
                                                        "5TH", "6TH", "7TH"};
        text(570, 452, frame.reverse ? "REV" : gears[frame.gear_index]);
    }
    // New diagnostic label requested by the host, not original game behavior.
    layout_ = UiLayout::center;
    if (frame.developer_build) {
        layout_ = UiLayout::bottom_center;
        constexpr std::string_view label = "DEV BUILD BY NURUPO";
        int width = -2;
        for (unsigned char character : label)
            width += (character == ' ' ? font_.space_width() : font_.glyph(character).width + 2);
        // Preserve the requested bottom-center watermark, reserving a separate
        // small row below the original y440 notification and its full glyph height.
        constexpr float scale = .4f;
        const auto first = commands_.size();
        text(0, 0, label);
        const float left = 320 - width * scale / 2;
        const float top = 480 - font_.height() * scale - 3;
        for (auto i = first; i < commands_.size(); ++i)
            commands_[i].transform_layout(left, top, scale, scale);
    }
    layout_ = UiLayout::center;
    if (!terminal && lap_update_ && frame.race_info && !frame.cockpit) {
        layout_ = UiLayout::top_left;
        const auto& race = *frame.race_info;
        text(5, 5,
             "LAP " + std::to_string(std::min(race.completed_laps + 1, race.total_laps)) + "/" +
                 std::to_string(race.total_laps));
        text(5, font_.height() + 10,
             std::to_string(race.rank) + "/" + std::to_string(race.racer_count));
    }
    layout_ = UiLayout::center;
    if (!frame.status_text.empty()) {
        int width = -2;
        for (unsigned char character : frame.status_text)
            width += (character == ' ' ? font_.space_width() : font_.glyph(character).width + 2);
        text((640 - width) / 2, 100, frame.status_text);
    }
    if (!terminal && frame.equipment && !frame.cockpit) {
        layout_ = UiLayout::bottom_left;
        const auto result = draw_equipment(*frame.equipment);
        if (result != Result::ok)
            return result;
    }
    if ((terminal || track_map_) &&
        (terminal || !frame.equipment || frame.equipment->selected_item == 0)) {
        layout_ = frame.cockpit ? UiLayout::center : UiLayout::bottom_left;
        if (!frame.cockpit)
            sprite(map_texture_, {0, 352, 128, 128}, 0.7f);
        const auto map_origin = frame.cockpit ? cockpit_->map_offset(frame.cockpit_character)
                                              : std::array<int, 2>{0, 352};
        for (std::size_t i = 0; i < frame.racers.size(); ++i) {
            const auto& racer = frame.racers[i];
            if (racer.hidden_on_map && i != frame.player_index)
                continue;
            const auto& dot = dots_[racer.character_index];
            const auto position = map_.project(racer.position, map_origin[0], map_origin[1]);
            HudRect rect{position[0] - dot.width / 2, position[1] - dot.height / 2, dot.width,
                         dot.height};
            sprite(dot, rect, 1, i == frame.player_index ? 1 : 100.0f / 255);
            if (i == frame.player_index)
                sprite(border_, rect);
        }
        if (!frame.cockpit)
            for (std::size_t slot = 0; slot < frame.racers.size(); ++slot) {
                if (!frame.ranking.empty() && frame.ranking.size() != frame.racers.size())
                    return Result::invalid_argument;
                const auto i = frame.ranking.empty() ? slot : frame.ranking[slot];
                if (i >= frame.racers.size())
                    return Result::invalid_argument;
                const auto& racer = frame.racers[i];
                const auto tint = i == frame.player_index ? 1.0f : 100.0f / 255;
                const HudRect rect{4, 360 + static_cast<int>(slot) * 20, 17, 17};
                sprite(portraits_[racer.character_index], rect, 1, tint);
                if (racer.eliminated)
                    sprite(eliminated_, rect, 1, tint);
                else if (racer.finished)
                    sprite(finished_, rect, 1, tint);
            }
    }
    layout_ = UiLayout::center;
    if (player.eliminated && frame.spectator_is_player) {
        constexpr std::string_view label = "CAR ELIMINATED";
        int width = -2;
        for (unsigned char character : label)
            width += (character == ' ' ? font_.space_width() : font_.glyph(character).width + 2);
        const auto first = commands_.size();
        text((640 - width) / 2, 400, label);
        for (auto i = first; i < commands_.size(); ++i) {
            commands_[i].top = {229.f / 255, 0, 0, 229.f / 255};
            commands_[i].bottom = {229.f / 255, 229.f / 255, 0, 229.f / 255};
        }
    }
    if (!terminal) {
        layout_ = UiLayout::bottom_center;
        const auto result = draw_ammunition_notices(frame.ammunition_notices);
        if (result != Result::ok)
            return result;
    }
    return submit();
}
void RaceFrontend::advance_fade(float delta) {
    if (std::isfinite(delta) && delta >= 0)
        fade_remaining_ = std::max(0.f, fade_remaining_ - delta);
}
Result RaceFrontend::submit() {
    layout_ = UiLayout::fill;
    // User-requested transition covers the world and HUD, including hidden-HUD intros.
    if (fade_remaining_ > 0)
        sprite(fade_pixel_, {0, 0, 640, 480}, fade_remaining_ / .5f);
    if (transition_opacity_ > 0)
        sprite(fade_pixel_, {0, 0, 640, 480}, std::clamp(transition_opacity_, 0.f, 1.f));
    return state_.ui_images(commands_);
}
} // namespace roadwars
