extends SceneTree

func _initialize() -> void:
    call_deferred("run")

func check(ok: bool, message: String) -> bool:
    if not ok:
        push_error(message)
        quit(1)
    return ok

func read_frame() -> Image:
    for i in range(5):
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func matches_original(before: Image, after: Image) -> bool:
    # Average small regions so subpixel coverage changes do not mask a lighting regression.
    for frame in [before, after]:
        frame.resize(32, 18, Image.INTERPOLATE_LANCZOS)
    for y in range(before.get_height()):
        for x in range(before.get_width()):
            var a := before.get_pixel(x, y)
            var b := after.get_pixel(x, y)
            if maxf(absf(a.r - b.r), maxf(absf(a.g - b.g), absf(a.b - b.b))) > 0.025:
                return false
    return true

func run() -> void:
    root.unfocusable = true
    var out := ""
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="):
            out = arg.trim_prefix("--capture-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not check(host.graphics_test_apply({"pipeline": 0, "preset": 1}, false), "Original unavailable"):
        return
    host.restart_smoke_scene()
    host.set_camera_view_for_test(1)
    for tick in range(80):
        host.competition_test_step(0.1, true)
    var world = host.get_node("Presentation")
    var sun: DirectionalLight3D = world.get_node("Sun")
    var env: Environment = world.get_node("Environment").environment
    var camera: Camera3D = world.get_node("Camera")
    var pose := camera.global_transform
    var car: Vector3 = host.get_vehicle_position()
    var models := {}
    for node in world.find_children("*", "MeshInstance3D", true, false):
        if node.mesh and node.mesh.get_surface_count():
            models[node] = node.mesh.get_rid()
    var original: Image = await read_frame()
    print("CLASSIC_VIEW live switch")
    var state: Dictionary = host.classic_graphics_debug({"enhanced": true})
    if not check(state.has("track") and sun.shadow_enabled and env.tonemap_mode == Environment.TONE_MAPPER_ACES, "Live Enhanced switch failed"):
        return
    if not check(is_equal_approx(sun.rotation_degrees.x, state.sun_pitch), "Track sun direction mismatch"):
        return
    var modes := ["final", "original", "albedo", "normals", "direct", "indirect", "cascades", "ao"]
    for i in range(modes.size()):
        print("CLASSIC_VIEW ", modes[i])
        host.classic_graphics_debug({"view": i})
        if not check(sun.shadow_enabled == (i != 1 and i != 5), "Lighting isolation failed"):
            return
        var frame: Image = await read_frame()
        if i == 1 and not check(matches_original(original.duplicate(), frame.duplicate()), "Returning to Original changed the image"):
            return
        if not out.is_empty():
            DirAccess.make_dir_recursive_absolute(out)
            if not check(frame.save_png(out.path_join(modes[i]+".png")) == OK, "Capture failed"):
                return
    for node in models:
        if not check(is_instance_valid(node) and node.mesh.get_rid() == models[node], "Pipeline switch replaced source geometry"):
            return
    if not check(pose == camera.global_transform and car == host.get_vehicle_position(), "Pipeline switch moved the race"):
        return
    host.classic_graphics_debug({"view": 0, "Height fog": false, "Distance fog": false,
        "Environment reflections": false, "Directional sunlight": false, "Bloom": false})
    if not check(not env.fog_enabled and not env.glow_enabled and sun.light_energy == 0 and env.reflected_light_source == Environment.REFLECTION_SOURCE_DISABLED, "Independent switches failed"):
        return
    host.classic_graphics_debug({"Height fog": true})
    if not check(env.fog_enabled and env.fog_density == 0 and env.fog_height_density > 0, "Height fog isolation failed"):
        return
    host.classic_graphics_debug({"Height fog": false, "Distance fog": true})
    if not check(env.fog_enabled and env.fog_density > 0 and env.fog_height_density == 0, "Distance fog isolation failed"):
        return
    # Comparison starts from an actual Original race; the race never advances between readbacks.
    if not out.is_empty():
        original.save_png(out.path_join("original-entry.png"))
    if "--check-profile-save" in OS.get_cmdline_user_args():
        var saved: Dictionary = host.classic_graphics_debug({"exposure": 1.17, "save": true})
        if not check(saved.status == "Track profile saved", "Could not persist track profile"):
            return
        host.restart_smoke_scene()
        var loaded: Dictionary = host.classic_graphics_debug({})
        if not check(is_equal_approx(loaded.exposure, 1.17) and not loaded["Directional sunlight"], "Profile reload failed"):
            return
    root.remove_child(host)
    host.free()
    print("ROADWARS_CLASSIC_PIPELINE_OK ",state.track," surfaces ",models.size())
    quit()
