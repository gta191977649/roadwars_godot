extends SceneTree

# Run against a stock track with --race, --race-track and the installed assets.
const WATER_MATERIAL_COUNTS := {
    "Badlands": 2, "City Assault": 1, "Jackknife": 2, "Mystic Canyon": 1, "Sidewinder": 2
}

func _initialize() -> void:
    call_deferred("run")

func water_materials(world: Node, marker := "uniform vec4 water_response") -> Array[ShaderMaterial]:
    var result: Array[ShaderMaterial] = []
    for node in world.find_children("*", "MeshInstance3D", true, false):
        var instance := node as MeshInstance3D
        if not instance.mesh:
            continue
        for index in instance.mesh.get_surface_count():
            var mat := instance.get_active_material(index) as ShaderMaterial
            if mat and marker in mat.shader.code and mat not in result:
                result.append(mat)
    return result

func check(host: Node, track: String) -> bool:
    for quality in [0, 1, 2]:
        var start_original: bool = quality == 0
        if not host.graphics_test_apply({"pipeline": int(not start_original), "preset": quality}, false):
            return false
        host.restart_smoke_scene()
        if not host.competition_test_step(.1, true):
            return false
        var world := host.get_node("Presentation")
        if start_original:
            if not water_materials(world).is_empty():
                return false
            host.classic_graphics_debug({"enhanced": true, "view": 0})
            if not host.competition_test_step(0.0, false):
                return false
        var water := water_materials(world)
        if water.size() != WATER_MATERIAL_COUNTS.get(track, 0):
            push_error("Unexpected water material count on %s: %d" % [track, water.size()])
            return false
        for mat in water:
            if mat.get_shader_parameter("water_detail") != quality:
                return false
            if mat.get_shader_parameter("water_response").y <= 0.0:
                return false
        var outdoor := water_materials(world, "uniform float absorption_length")
        var expected_outdoor := water.size() - int(track == "Jackknife")
        if outdoor.size() != expected_outdoor:
            return false
        for mat in outdoor:
            if "texture(diffuse_map" in mat.shader.code or mat.get_shader_parameter("absorption_length") <= 0.0:
                return false
        if not outdoor.is_empty() and DisplayServer.get_name() != "headless":
            var mirror := world.find_child("WaterMirror", true, false)
            if not mirror or not mirror.is_processing() or not mirror.get("enabled"):
                return false
        var tunnel := water_materials(world, "varying float transmitted_caustic;")
        if (track == "Jackknife" and tunnel.size() < 3) or (track != "Jackknife" and not tunnel.is_empty()):
            return false
        var daylight := water_materials(world, "varying float tunnel_daylight;")
        if track == "Jackknife" and daylight.size() <= tunnel.size():
            return false
        if track != "Jackknife" and not daylight.is_empty():
            return false
        var shafts := world.get_node_or_null("TunnelSunShafts") as MeshInstance3D
        if (track == "Jackknife") != (shafts != null):
            return false
        if shafts and shafts.visible != (quality > 0):
            return false
        if water.is_empty():
            continue
        var frozen: float = water[0].get_shader_parameter("water_seconds")
        for frame in 3:
            await process_frame
            if not host.competition_test_step(0.0, false):
                return false
            if shafts and shafts.visible and (shafts.get_active_material(0) as ShaderMaterial).get_shader_parameter("water_seconds") != frozen:
                return false
            for mat in water + tunnel:
                if mat.get_shader_parameter("water_seconds") != frozen:
                    return false
        if not host.competition_test_step(.1, true) or water[0].get_shader_parameter("water_seconds") <= frozen:
            return false
        host.classic_graphics_debug({"enhanced": false, "view": 1})
        if shafts and shafts.visible:
            return false
        if not water_materials(world).is_empty() or not water_materials(world, "varying float transmitted_caustic;").is_empty():
            return false
        host.classic_graphics_debug({"enhanced": true, "view": 0})
        if water_materials(world).size() != water.size():
            return false
    return true

func run() -> void:
    var track := "Dark Forest"
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--race-track="):
            track = arg.trim_prefix("--race-track=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await check(host, track)
    root.remove_child(host)
    host.free()
    await create_timer(.2).timeout
    if ok:
        print("ROADWARS_WATER_OK ", track)
    else:
        push_error("Water surface regression on " + track)
    quit(0 if ok else 1)
