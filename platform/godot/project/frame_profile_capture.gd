extends SceneTree

var draw_times := PackedInt64Array()

func record_draw() -> void:
    draw_times.append(Time.get_ticks_usec())

func _initialize() -> void:
    call_deferred("run_capture")

func run_capture() -> void:
    root.size = Vector2i(1280, 720)
    var duration = 25.0
    var label = "baseline"
    var output_path = ""
    var fps_limit = -1
    var driving = false
    for argument in OS.get_cmdline_user_args():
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
    host.competition_test_step(0, true)
    var load_us = Time.get_ticks_usec() - load_start
    root.size = Vector2i(1280, 720)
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
    if output_path.is_empty():
        output_path = "res://../../../build/frame_profile_" + label + ".json"
    var file = FileAccess.open(output_path, FileAccess.WRITE)
    file.store_string(JSON.stringify({"frames": data, "timing": timing, "race": race_state,
                                     "capture_start_us": start, "load_us": load_us, "draw_us": draw_times,
                                     "ticks": host.get_simulation_ticks(), "speed": host.get_vehicle_speed()}, "  "))
    file.close()
    timing.erase("samples_ms")
    print("FRAME_PROFILE_CAPTURE ", label, " frames=", data.size(), " ", JSON.stringify(timing))
    root.remove_child(host)
    host.free()
    await process_frame
    await process_frame
    print("ROADWARS_FRAME_PROFILE_OK")
    quit(0)
