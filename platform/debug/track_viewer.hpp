#pragma once
#include "game_src/interfaces/classic_graphics.hpp"
#include "game_src/interfaces/graphics_settings.hpp"
#include "game_src/unresolved/race_loadout.hpp"
#include "platform/godot/presentation/frontend_scene.hpp"
#include "platform/godot/presentation/race_presentation.hpp"
#include <array>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace roadwars {
class DebugOverlayAdapter;
class GodotScenePresentation;
class GraphicsSettingsAdapter;

// New host-only editing data. Positions use the original +Z-forward coordinates.
struct TrackViewerVehicle {
    std::uint64_t id{};
    std::string model;
    RaceLoadout loadout;
    Vec3 position{}, angles{};
    std::array<float, 4> damage{}; // Front, right, rear, left, normalized.
    std::uint32_t damage_seed{31};
    bool visible{true};
};
struct TrackViewerDocument {
    std::string track;
    std::vector<TrackViewerVehicle> vehicles;
    Vec3 eye{};
    float yaw{}, pitch{}, fov{CameraFrame{}.vertical_fov_degrees};
    double seconds{};
};

class TrackViewerController final {
  public:
    TrackViewerController(godot::Node&, ResourceStore&, GodotScenePresentation&,
                          GraphicsSettingsAdapter&, DebugOverlayAdapter&, std::string track,
                          std::string car, std::optional<ClassicGraphics> race_profile = {},
                          float race_fov = CameraFrame{}.vertical_fov_degrees);
    ~TrackViewerController();
    void tick(double delta, bool focused);
    void draw_ui();
    void input(const godot::Ref<godot::InputEvent>&);
    void focus_lost();
    void post_draw();
    bool wants_exit() const { return exit_requested_; }
    godot::Dictionary debug_state() const;
    // Semantic fixture entry; normal user interaction uses the same document/operation path.
    bool debug_action(const godot::Dictionary&);

  private:
    struct Visual {
        std::uint64_t id{};
        std::unique_ptr<GodotFrontendScene> scene;
        std::array<Vec3, 2> bounds;
    };
    enum class Pending { none, track, load, exit };
    struct Capture {
        bool active{}, pair{}, original_enhanced{}, original_hidden{}, original_playing{};
        int stage{}, frames{}, stable{};
        std::uint64_t compilations{};
        godot::Vector2 size;
        godot::String directory;
        godot::Ref<godot::Image> original;
        godot::Dictionary metadata;
    };
    godot::Node& host_;
    ResourceStore& resources_;
    GodotScenePresentation& renderer_;
    GraphicsSettingsAdapter& graphics_;
    DebugOverlayAdapter& overlay_;
    std::unique_ptr<RacePresentation> world_;
    TrackViewerDocument document_;
    std::vector<Visual> visuals_;
    std::vector<std::string> tracks_, cars_, layouts_;
    std::vector<std::string> tire_types_, tire_qualities_;
    std::vector<godot::Dictionary> undo_, redo_;
    godot::Dictionary edit_before_;
    godot::Dictionary saved_;
    ClassicGraphics entry_classic_;
    ClassicGraphics baseline_profile_;
    GraphicsSettings baseline_quality_;
    GraphicsSettings entry_graphics_;
    bool entry_exclusive_{}, entry_console_{};
    bool dirty_{}, flying_{}, dragging_{}, rotate_tool_{}, snap_{true}, playing_{};
    bool hidden_{}, exit_requested_{}, show_files_{};
    bool ignore_motion_{};
    std::set<int> keys_;
    int selected_{}, selected_axis_{-1};
    int wheel_mode_{};
    int narrow_panel_{};
    godot::Dictionary ui_positions_;
    std::uint64_t next_id_{1};
    float speed_{20}, sensitivity_{.12f};
    godot::Vector2 mouse_, drag_mouse_;
    Vec3 drag_position_{}, drag_angles_{};
    float drag_height_{};
    std::array<char, 128> layout_name_{};
    std::array<char, 96> car_filter_{}, track_filter_{};
    std::string status_, pending_value_;
    Pending pending_{Pending::none};
    Capture capture_;
    std::uint64_t last_draw_frame_{~std::uint64_t{}};

    void discover_assets();
    void load_world();
    Visual make_visual(const TrackViewerVehicle&);
    void refresh_visual(std::size_t);
    void update_presentation();
    void focus_selected();
    void ground_vehicle(std::size_t);
    void add_vehicle(std::string_view);
    void duplicate_selected();
    void delete_selected();
    bool switch_pipeline(bool enhanced);
    bool enhanced() const;
    void begin_edit();
    void end_edit();
    void remember(const godot::Dictionary&);
    void undo(bool redo);
    godot::Dictionary serialize() const;
    TrackViewerDocument parse(const godot::Dictionary&) const;
    void restore(const godot::Dictionary&);
    void update_dirty();
    bool save();
    void request(Pending, std::string value = {});
    void execute_pending();
    void refresh_layouts();
    void draw_graphics_controls();
    void reset_graphics();
    void begin_capture(bool pair);
    void finish_capture(std::string message);
    void draw_gizmo();
    int hit_gizmo(godot::Vector2) const;
    bool plane_point(godot::Vector2, float height, Vec3&) const;
    int pick_vehicle(godot::Vector2) const;
};
} // namespace roadwars
