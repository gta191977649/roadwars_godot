#pragma once
#include "game_src/unresolved/race_frontend.hpp"
#include "platform/godot/presentation/scene_state.hpp"

namespace roadwars {
class HudBitmapFont {
  public:
    Result decode(const Bitmap&, std::span<const unsigned char> alphabet);
    const HudRect& glyph(unsigned char character) const { return glyphs_[character]; }
    int height() const { return height_; }
    int space_width() const { return space_width_; }

  private:
    std::array<HudRect, 256> glyphs_{};
    int height_{}, space_width_{};
};
class CockpitFrontend;
class RaceFrontend {
  public:
    explicit RaceFrontend(SceneState& renderer);
    ~RaceFrontend();
    RaceFrontend(const RaceFrontend&) = delete;
    RaceFrontend& operator=(const RaceFrontend&) = delete;
    Result load(ResourceStore&, std::string_view track, Vec3 start,
                std::span<const std::string> characters, std::string& error);
    Result update(const FrontendFrame&);
    Result configure_equipment(ResourceStore&, std::string_view car,
                               const std::array<std::string, 3>& weapons, std::string& error);
    void stop();
    const FrontendMapSettings& map_settings() const { return map_; }
    std::span<const UiImage> commands() const { return commands_; }
    void set_visible(bool visible) { visible_ = visible; }
    void set_transition_opacity(float opacity) { transition_opacity_ = opacity; }
    void start_fade_in() { fade_remaining_ = .5f; }
    void advance_fade(float delta);

  private:
    struct Sprite {
        TextureHandle texture;
        int width{}, height{};
    };
    Result load_sprite(ResourceStore&, const std::string&, Sprite&, Bitmap* decoded = nullptr);
    void sprite(const Sprite&, HudRect destination, float alpha = 1, float tint = 1,
                float degrees = 0, std::array<float, 2> pivot = {});
    void text(int x, int y, std::string_view, bool countdown = false);
    Result draw_equipment(const FrontendEquipmentFrame&);
    Result draw_ammunition_notices(std::span<const AmmunitionNotice>);
    Result submit();
    SceneState& state_;
    std::unique_ptr<CockpitFrontend> cockpit_;
    bool loaded_{}, visible_{true}, speedometer_{}, track_map_{}, lap_update_{};
    FrontendMapSettings map_;
    HudBitmapFont font_, countdown_font_;
    Sprite meter_, needle_, map_texture_, border_, font_texture_, countdown_texture_, eliminated_,
        finished_, replay_base_, glass_;
    std::vector<Sprite> dots_, portraits_;
    std::vector<TextureHandle> textures_;
    std::vector<UiImage> commands_;
    std::array<Sprite, 3> weapon_icons_;
    Sprite nitrous_icon_, damage_background_, damage_shell_;
    std::array<HudRect, 5> damage_regions_;
    int internal_offset_{}, shell_offset_{};
    bool equipment_loaded_{};
    UiLayout layout_{UiLayout::center};
    Sprite fade_pixel_;
    float fade_remaining_{};
    float transition_opacity_{};
};
} // namespace roadwars
