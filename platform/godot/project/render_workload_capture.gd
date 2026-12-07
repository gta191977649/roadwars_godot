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

func check_entities(host) -> bool:
    var state: Dictionary = host.get_presentation_state()
    var world: Node = host.get_node("Presentation")
    # Older staged DLLs can still be profiled as baselines.
    if not state.has("model_nodes_consistent"):
        return "--legacy-workload-baseline" in OS.get_cmdline_user_args() and not state.instances.is_empty()
    return (state.model_nodes_consistent and state.model_count > 0 and
            world.find_children("Mesh_*","MeshInstance3D",true,false).size() == state.model_count and
            world.find_children("*","GPUParticles3D",true,false).size() == state.particle_pool_count)

func run_capture() -> void:
    root.size = Vector2i(1280, 720)
    Engine.max_fps = 120
    var scenario = "no_overlay"
    var pipeline := -1
    var output = ""
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--workload-pipeline="):
            pipeline = 0 if argument.ends_with("original") else 1
        if argument.begins_with("--workload="):
            scenario = argument.trim_prefix("--workload=")
        if argument.begins_with("--workload-output="):
            output = argument.trim_prefix("--workload-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.notification(MainLoop.NOTIFICATION_APPLICATION_FOCUS_IN)
    var mine_hit: bool = scenario == "mine_hit"
    if pipeline >= 0:
        if not host.graphics_test_apply({"pipeline":pipeline,"preset":1},false):
            push_error("Cannot apply requested workload pipeline")
            quit(1)
            return
        host.restart_smoke_scene()
    if mine_hit:
        host.graphics_test_apply({"pipeline":1,"preset":1},false)
        host.restart_smoke_scene()
    for tick in range(360):
        if not host.profile_competition_step(0.1, not mine_hit, -1, false):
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
    if mine_hit:
        if host.get_competition_state().loadouts.back().weapons[2] != "REACTIVE MINES":
            push_error("Expected the seeded reactive mine loadout")
            quit(1)
            return
        # Drop the mine, wait for owner immunity to expire, then reverse toward it.
        for tick in 168:
            var ok: bool
            if tick < 150:
                ok = host.profile_competition_step(1./60., false, 2 if tick == 0 else -1, false)
            else:
                ok = host.drive_test_step(1./60., 0., 0., 1., false)
            if not ok:
                push_error("Mine deployment or approach failed")
                quit(1)
                return
            await process_frame
    else:
        for tick in range(60):
            host.profile_competition_step(1.0 / 60.0, true, -1, false)
            await process_frame
    var initial_y: float = host.get_vehicle_position().y
    var peak_rise := 0.0
    if not check_entities(host):
        push_error("Loaded race entities disagree with the native scene tree")
        quit(1)
        return
    var first_frame = Engine.get_process_frames()
    var draw_calls: Array = []
    for tick in range(240):
        if scenario == "track_switch" and tick in [80, 160]:
            if not host.request_race_debug_track("Badlands" if tick == 80 else "Dark Forest"):
                push_error("Workload track request failed")
                quit(1)
                return
        var slot = (tick / 12) % 3 if scenario == "weapons" and tick % 12 == 0 else -1
        if not host.profile_competition_step(1.0 / 60.0, not mine_hit, slot, tick % 60 == 0):
            push_error("Measured workload step failed")
            quit(1)
            return
        if mine_hit:
            peak_rise = maxf(peak_rise,host.get_vehicle_position().y-initial_y)
        draw_calls.append(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
        await process_frame
    if mine_hit and (peak_rise < 4.0 or host.get_vehicle_position().y-initial_y > 1.0):
        push_error("Expected a reactive mine launch and landing")
        quit(1)
        return
    if not check_entities(host):
        push_error("Presented race entities disagree with the native scene tree")
        quit(1)
        return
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
    if mine_hit: result["peak_rise"] = peak_rise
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
