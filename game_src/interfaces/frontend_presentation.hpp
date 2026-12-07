#pragma once
#include "game_src/interfaces/ui_layout.hpp"
#include "game_src/unresolved/race_frontend.hpp"
#include "game_src/unresolved/race_loadout.hpp"
#include "game_src/unresolved/vehicle_damage_visuals.hpp"
#include <functional>
#include <memory>

namespace roadwars {
// Opaque visual identity. It conveys no GPU object or rendering authority.
struct PresentationAssetId {
    std::uint64_t value{};
};
struct FrontendSprite {
    PresentationAssetId texture;
    int width{}, height{};
};
enum class FrontendVerticalAlign { top, center };
enum class FrontendFont { title, small, body, arial, menu, cyber16, cyber14, score, nebula };

// Immutable backend-owned backdrop. The game may retain it, but cannot inspect geometry.
struct FrontendLayer {
    virtual ~FrontendLayer() = default;
};
using FrontendLayerState = std::shared_ptr<const FrontendLayer>;
struct FrontendVideoAudio;
struct FrontendMovieEvent {
    std::uint64_t request_id{};
    bool completed{};
    Result result{Result::ok};
};
class FrontendMovie {
  public:
    virtual ~FrontendMovie() = default;
    virtual std::uint64_t request_id() const = 0;
    virtual double duration() const = 0;
    virtual FrontendMovieEvent advance_to(double seconds) = 0;
    virtual const FrontendVideoAudio* audio() const = 0;
};

// Semantic UI inputs; all glyph geometry and draw submission belong to the backend.
class FrontendCanvas {
  public:
    virtual ~FrontendCanvas() = default;
    virtual Result load(std::string& error) = 0;
    virtual Result asset(std::string_view path, FrontendSprite& output) = 0;
    virtual void begin() = 0;
    virtual void set_layout(UiLayout) = 0;
    Result layout_sprite(std::string_view path, HudRect rect, UiLayout layout, float alpha = 1,
                         float tint = 1) {
        set_layout(layout);
        const auto result = sprite(path, rect, alpha, tint);
        set_layout(UiLayout::center);
        return result;
    }
    virtual void append(const FrontendLayerState&) = 0;
    virtual FrontendLayerState commands() const = 0;
    virtual Result submit() = 0;
    virtual void sprite(const FrontendSprite&, HudRect, float alpha = 1, float tint = 1) = 0;
    virtual Result sprite(std::string_view path, HudRect, float alpha = 1, float tint = 1) = 0;
    virtual void sprite_region(const FrontendSprite&, HudRect source, HudRect destination,
                               std::array<float, 4> color) = 0;
    virtual void rectangle(HudRect, std::array<float, 4> color) = 0;
    virtual void text(FrontendFont, float x, float y, std::string_view, bool centered = false,
                      float scale = 1, std::uint32_t top = 0xffffffff,
                      std::uint32_t bottom = 0xffffffff,
                      FrontendVerticalAlign vertical = FrontendVerticalAlign::top,
                      float top_offset_x = 0) = 0;
    virtual void surface_text(FrontendFont, int x, int y, std::string_view, float source_scale,
                              HudRect destination, int surface_width, int surface_height) = 0;
    virtual int text_width(FrontendFont, std::string_view, float scale = 1) const = 0;
    virtual int font_height(FrontendFont, float scale = 1) const = 0;
    virtual Result movie(FrontendMovie&, double seconds, HudRect destination) = 0;
    virtual ResourceStore& resources() = 0;
    virtual const std::string& error() const = 0;
};

// Scene requests preserve source animation timing, without exposing scene nodes or meshes.
class FrontendScene {
  public:
    using StoreProductResolver =
        std::function<Result(std::string& item, std::string& quality, std::string& error)>;
    virtual ~FrontendScene() = default;
    virtual Result load(std::string_view id, std::string_view character, int variant,
                        std::string& error) = 0;
    virtual Result advance(double elapsed_seconds) = 0;
    virtual Result select_store_product(std::string_view item, std::string_view quality,
                                        std::string& error) = 0;
    virtual Result transition_store_product(std::string_view item, std::string_view quality,
        std::string& error, StoreProductResolver resolver = {}) = 0;
    virtual bool store_transition_active() const = 0;
    virtual unsigned drain_store_door_events() = 0;
    virtual void cancel_store_transition() = 0;
    virtual std::array<float, 2> store_door_positions() const = 0;
    virtual Result set_vehicle_loadout(const RaceLoadout&, std::string& error,
        const VehicleDamageVisualState* visual_state = nullptr) = 0;
    virtual void stop() = 0;
    virtual void set_visible(bool visible) = 0;
    virtual bool loaded() const = 0;
    virtual Vec3 camera_position() const = 0;
    virtual std::size_t camera_index() const = 0;
    virtual double elapsed_seconds() const = 0;
};

class FrontendPresentation {
  public:
    virtual ~FrontendPresentation() = default;
    virtual FrontendCanvas& canvas() = 0;
    virtual std::unique_ptr<FrontendScene> create_scene() = 0;
    virtual Result open_movie(std::string_view path, std::unique_ptr<FrontendMovie>&,
                              std::string& error) = 0;
};
} // namespace roadwars
