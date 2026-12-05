extends SceneTree
func _initialize() -> void:
    call_deferred("run_test")
func run_test() -> void:
    var cfg := ConfigFile.new()
    if cfg.load("user://graphics.cfg") != OK:
        push_error("Startup fixture missing saved cfg")
        quit(1)
        return
    var key := "rendering_device/driver.windows" if OS.get_name() == "Windows" else ("rendering_device/driver.macos" if OS.get_name() == "macOS" else "rendering_device/driver.linuxbsd")
    if OS.get_name() == "Windows" and cfg.get_value("rendering", "renderer/rendering_method.windows", cfg.get_value("rendering", "renderer/rendering_method", "forward_plus")) == "gl_compatibility":
        key = "gl_compatibility/driver.windows"
    var expected: String = cfg.get_value("rendering", key)
    if RenderingServer.get_current_rendering_driver_name() != expected:
        push_error("Saved backend was not applied before renderer initialization")
        quit(1)
        return
    if "--expect-legacy-style" in OS.get_cmdline_user_args():
        var host = ClassDB.instantiate("GameHost")
        root.add_child(host)
        var state: Dictionary = host.get_graphics_state()
        root.remove_child(host)
        host.free()
        if state.pipeline != 0 or state.shadows != 1 or state.fps_limit != 90:
            push_error("Legacy config lost its frame limit or selected the wrong style")
            quit(1)
            return
    print("ROADWARS_GRAPHICS_STARTUP_OK:", expected)
    quit()
