extends SceneTree

func _initialize() -> void:
    call_deferred("run_capture")

func key(code: Key) -> void:
    for pressed in [true, false]:
        var event = InputEventKey.new()
        event.keycode = code
        event.physical_keycode = code
        event.pressed = pressed
        root.push_input(event)

func pump(host) -> void:
    for frame in range(3):
        host.competition_test_step(0.0, true)
        await process_frame

func run_capture() -> void:
    root.size = Vector2i(1280, 720)
    Engine.max_fps = 120
    var scenario = "no_overlay"
    var output = ""
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--workload="):
            scenario = argument.trim_prefix("--workload=")
        if argument.begins_with("--workload-output="):
            output = argument.trim_prefix("--workload-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.notification(MainLoop.NOTIFICATION_APPLICATION_FOCUS_IN)
    for tick in range(360):
        if not host.profile_competition_step(0.1, true, -1, false):
            push_error("Workload warmup failed")
            quit(1)
            return
        await process_frame
    if scenario == "replay":
        key(KEY_ESCAPE)
        await pump(host)
        key(KEY_DOWN)
        await pump(host)
        key(KEY_DOWN)
        await pump(host)
        key(KEY_ENTER)
        await pump(host)
        if not host.get_competition_state().get("replaying", false):
            push_error("Workload did not enter real Replay")
            quit(1)
            return
    for tick in range(60):
        host.profile_competition_step(1.0 / 60.0, true, -1, false)
        await process_frame
    var first_frame = Engine.get_process_frames()
    var draw_calls: Array = []
    for tick in range(240):
        if scenario == "track_switch" and tick in [80, 160]:
            if not host.request_race_debug_track("Badlands" if tick == 80 else "Dark Forest"):
                push_error("Workload track request failed")
                quit(1)
                return
        var slot = (tick / 12) % 3 if scenario == "weapons" and tick % 12 == 0 else -1
        if not host.profile_competition_step(1.0 / 60.0, true, slot, tick % 60 == 0):
            push_error("Measured workload step failed")
            quit(1)
            return
        draw_calls.append(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
        await process_frame
    var rows: Array = []
    for row in host.get_frame_profile_trace():
        if row.frame >= first_frame:
            rows.append(row)
    await RenderingServer.frame_post_draw
    root.get_texture().get_image().save_png(output.trim_suffix(".json") + ".png")
    var result = {"scenario": scenario, "frames": rows, "draw_calls": draw_calls,
                  "godot_static_bytes": Performance.get_monitor(Performance.MEMORY_STATIC),
                  "godot_static_peak_bytes": Performance.get_monitor(Performance.MEMORY_STATIC_MAX),
                  "race": host.get_competition_state()}
    root.remove_child(host)
    if host.get_live_rids() != 0 or host.get_debug_live_rids() != 0:
        push_error("Workload teardown leaked owned RIDs")
        quit(1)
        return
    host.free()
    var file = FileAccess.open(output, FileAccess.WRITE)
    file.store_string(JSON.stringify(result))
    file.close()
    print("ROADWARS_RENDER_WORKLOAD_OK ", scenario)
    quit(0)
