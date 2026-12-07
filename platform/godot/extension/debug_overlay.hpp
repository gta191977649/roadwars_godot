#pragma once
#include "game_src/extensions/console_streams.hpp"
#include "platform/godot/debug/imgui_overlay.hpp"
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/logger.hpp>
#include <godot_cpp/classes/script_backtrace.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/classes/node2d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <memory>
#include <vector>

namespace roadwars {
class OverlayLogger : public godot::Logger {
    GDCLASS(OverlayLogger, godot::Logger)
  protected:
    static void _bind_methods() {}

  public:
    std::shared_ptr<extensions::DebugMessages> messages;
    void _log_message(const godot::String& message, bool error) override;
    void
    _log_error(const godot::String& function, const godot::String& file, int32_t line,
               const godot::String& code, const godot::String& rationale, bool editor_notify,
               int32_t error_type,
               const godot::TypedArray<godot::Ref<godot::ScriptBacktrace>>& backtraces) override;
};
class GodotScenePresentation;
class DebugOverlayAdapter {
  public:
    explicit DebugOverlayAdapter(godot::Node& host);
    ~DebugOverlayAdapter();
    void frame(double delta, bool interactive, GodotScenePresentation* renderer);
    bool input(const godot::Ref<godot::InputEvent>& event, bool interactive);
    void focus(bool focused);
    std::function<void()> extra_windows;
    void show_error(const char* message);
    extensions::DebugOverlay& ui() { return *ui_; }
    const std::shared_ptr<extensions::DebugMessages>& messages() const { return messages_; }
    std::uint64_t triangles() const { return triangles_; }
    int live_rids() const;

  private:
    std::uint64_t timing_frame_{~std::uint64_t{}}, timing_usec_{}, display_poll_usec_{};
    void render(ImDrawData* data);
    void draw_material_lab();
    godot::Viewport* viewport_;
    std::shared_ptr<extensions::DebugMessages> messages_;
    godot::Ref<OverlayLogger> logger_;
    std::unique_ptr<extensions::ConsoleStreams> streams_;
    std::unique_ptr<extensions::DebugOverlay> ui_;
    godot::CanvasLayer* layer_{};
    godot::Ref<godot::ImageTexture> font_;
    godot::Ref<godot::Texture2D> material_preview_;
    std::array<char, 1024> normal_path_{};
    godot::String normal_directory_;
    godot::PackedStringArray normal_folders_, normal_files_;
    bool normal_browser_refresh_{};
    struct DrawItem {
        godot::Node2D* node;
        godot::PackedInt32Array indices;
    };
    std::vector<DrawItem> draw_items_;
    std::uint64_t font_revision_{}, triangles_{};
};
} // namespace roadwars
