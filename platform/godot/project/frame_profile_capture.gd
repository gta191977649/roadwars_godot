extends SceneTree

var draw_times := PackedInt64Array()

func record_draw() -> void:
    draw_times.append(Time.get_ticks_usec())

func _initialize() -> void:
    call_deferred("run_capture")

func run_capture() -> void:
    root.size = Vector2i(1280, 720)
    root.set_flag(Window.FLAG_NO_FOCUS,true)
    var duration = 25.0
    var label = "baseline"
    var output_path = ""
    var fps_limit = -1
    var driving = false
    var pipeline := -1
    var preset := -1
    var resolution := Vector2i(1920,1080)
    var vsync := -1
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--profile-pipeline="): pipeline = 0 if argument.ends_with("original") else 1
        if argument.begins_with("--profile-preset="): preset = argument.trim_prefix("--profile-preset=").to_int()
        if argument.begins_with("--profile-vsync="): vsync = DisplayServer.VSYNC_ENABLED if argument.ends_with("on") else DisplayServer.VSYNC_DISABLED
        if argument.begins_with("--profile-resolution="):
            var dimensions := argument.trim_prefix("--profile-resolution=").split("x")
            resolution = Vector2i(int(dimensions[0]),int(dimensions[1]))
        if argument.begins_with("--profile-seconds="):
            duration = argument.trim_prefix("--profile-seconds=").to_float()
        if argument.begins_with("--profile-label="):
            label = argument.trim_prefix("--profile-label=")
        if argument.begins_with("--profile-output="):
            output_path = argument.trim_prefix("--profile-output=")
        if argument.begins_with("--profile-fps="):
            fps_limit = argument.trim_prefix("--profile-fps=").to_int()
        if argument == "--profile-drive":
            driving = true
    var load_start = Time.get_ticks_usec()
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process_input(false)
    var settings := {}
    if pipeline >= 0: settings.pipeline = pipeline
    if preset >= 0: settings.preset = preset
    if not settings.is_empty():
        if not host.graphics_test_apply(settings,false):
            push_error("Cannot apply profile graphics settings")
            quit(1)
            return
        host.restart_smoke_scene()
    host.competition_test_step(0, true)
    var load_us = Time.get_ticks_usec() - load_start
    root.size = resolution
    if vsync >= 0: DisplayServer.window_set_vsync_mode(vsync)
    if fps_limit >= 0:
        Engine.max_fps = fps_limit
    if driving:
        var throttle := InputEventKey.new()
        throttle.keycode = KEY_W
        throttle.physical_keycode = KEY_W
        throttle.pressed = true
        Input.parse_input_event(throttle)
    RenderingServer.frame_post_draw.connect(record_draw)
    var start = Time.get_ticks_usec()
    while Time.get_ticks_usec() - start < duration * 1000000:
        await process_frame
    RenderingServer.frame_post_draw.disconnect(record_draw)
    host.set_process(false)
    var data = host.get_frame_profile_trace()
    var timing = host.get_frame_timing_state()
    var race_state = host.get_competition_state()
    timing["refresh_hz"] = DisplayServer.screen_get_refresh_rate(root.current_screen)
    timing["vsync_mode"] = DisplayServer.window_get_vsync_mode()
    timing["fps_limit"] = Engine.max_fps
    timing["viewport"] = [root.size.x, root.size.y]
    timing["window_focused"] = root.has_focus()
    timing["window_drawable"] = DisplayServer.window_can_draw()
    if output_path.is_empty():
        output_path = "res://../../../build/frame_profile_" + label + ".json"
    var file = FileAccess.open(output_path, FileAccess.WRITE)
    file.store_string(JSON.stringify({"frames": data, "timing": timing, "race": race_state,
                                     "capture_start_us": start, "graphics":host.get_graphics_state(), "load_us": load_us, "draw_us": draw_times,
                                     "ticks": host.get_simulation_ticks(), "speed": host.get_vehicle_speed()}, "  "))
    file.close()
    timing.erase("samples_ms")
    print("FRAME_PROFILE_CAPTURE ", label, " frames=", data.size(), " ", JSON.stringify(timing))
    root.remove_child(host)
    host.free()
    await process_frame
    await create_timer(0.2).timeout
    print("ROADWARS_FRAME_PROFILE_OK")
    quit(0)
