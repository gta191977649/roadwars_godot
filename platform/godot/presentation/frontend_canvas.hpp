#pragma once
#include "game_src/interfaces/frontend_presentation.hpp"
#include "platform/godot/presentation/race_frontend.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include <map>

namespace roadwars {
class GodotFrontendCanvas final : public FrontendCanvas {
  public:
    GodotFrontendCanvas(ResourceStore& resources, SceneState& renderer)
        : resources_(resources), state_(renderer) {}
    ~GodotFrontendCanvas();
    GodotFrontendCanvas(const GodotFrontendCanvas&) = delete;
    GodotFrontendCanvas& operator=(const GodotFrontendCanvas&) = delete;
    Result load(std::string& error);
    Result asset(std::string_view path, FrontendSprite& output);
    Result bitmap(const Bitmap&, FrontendSprite& output);
    void release(FrontendSprite&);
    void begin();
    void set_layout(UiLayout layout) override { layout_ = layout; }
    void append(const FrontendLayerState&) override;
    void append(std::span<const UiImage> commands);
    void sprite_region(const FrontendSprite&, HudRect, HudRect, std::array<float, 4>) override;
    Result movie(FrontendMovie&, double, HudRect) override;
    Result submit();
    void sprite(const FrontendSprite&, HudRect, float alpha = 1, float tint = 1);
    Result sprite(std::string_view path, HudRect, float alpha = 1, float tint = 1);
    void rectangle(HudRect, std::array<float, 4> color);
    void text(FrontendFont, float x, float y, std::string_view, bool centered = false,
              float scale = 1, std::uint32_t top = 0xffffffff, std::uint32_t bottom = 0xffffffff,
              FrontendVerticalAlign vertical = FrontendVerticalAlign::top, float top_offset_x = 0);
    void surface_text(FrontendFont, int x, int y, std::string_view, float source_scale,
                      HudRect destination, int surface_width, int surface_height);
    int text_width(FrontendFont, std::string_view, float scale = 1) const;
    int font_height(FrontendFont, float scale = 1) const;
    FrontendLayerState commands() const override;
    std::span<const UiImage> images() const { return commands_; }
    ResourceStore& resources() { return resources_; }
    const std::string& error() const { return error_; }

  private:
    struct Font {
        HudBitmapFont glyphs;
        FrontendSprite sprite;
        int spacing{};
    };
    ResourceStore& resources_;
    SceneState& state_;
    std::map<std::string, FrontendSprite> assets_;
    std::array<Font, 9> fonts_;
    FrontendSprite white_;
    std::vector<UiImage> commands_;
    std::string error_;
    Result frame_result_{Result::ok};
    UiLayout layout_{UiLayout::center};
};
} // namespace roadwars
