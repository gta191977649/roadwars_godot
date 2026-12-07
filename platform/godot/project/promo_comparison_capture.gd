extends SceneTree

func _initialize() -> void:
    call_deferred("capture")

func components(v: Vector3) -> Array:
    return [v.x, v.y, v.z]

func capture() -> void:
    root.unfocusable = true
    var pipeline := 0
    var output := ""
    var shot := "urban"
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--promo-pipeline="): pipeline = int(arg.get_slice("=",1))
        if arg.begins_with("--promo-output="): output = arg.trim_prefix("--promo-output=")
        if arg.begins_with("--promo-shot="): shot = arg.trim_prefix("--promo-shot=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not host.graphics_test_apply({"pipeline":pipeline,"preset":2,"aa":3,"render_scale":1.0},false):
        push_error("Cannot apply promotional capture quality")
        quit(1)
        return
    host.restart_smoke_scene()
    root.size = Vector2i(2560,1440)
    var warmup_ticks := 180 if shot.begins_with("undersea") or shot == "sunlight" else 900
    for tick in warmup_ticks:
        if not host.competition_test_step(1.0/60.0,true):
            push_error("Cannot prepare matched race state")
            quit(1)
            return
    host.set_camera_view_for_test(0)
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var p: Vector3 = host.get_vehicle_position()
    var center := Vector3(p.x,p.y,-p.z) + Vector3.UP * 1.25
    var angle: float = deg_to_rad(host.get_vehicle_heading())
    var forward := Vector3(sin(angle),0,-cos(angle))
    var right := Vector3(cos(angle),0,sin(angle))
    var target := center
    if shot == "undersea":
        camera.global_position = Vector3(-900,-1,265)
        target = Vector3(-940,1,265)
        camera.fov = 64.0
    elif shot == "undersea_ceiling":
        camera.global_position = Vector3(-900,-1,265)
        target = Vector3(-910,8.25,267)
        camera.fov = 65.0
    elif shot == "sunlight":
        # The track's authored solar direction, identical in both camera runs.
        # Offset it from the image centre to retain foreground and readable silhouettes.
        var solar_direction := Basis.from_euler(Vector3(deg_to_rad(-20),deg_to_rad(-75),0)).z
        # Frame the existing palm canopy against the sun, preserving foreground detail.
        var crown := Vector3(-394.9266,10.0,317.4275)
        camera.global_position = crown-solar_direction*20.0-solar_direction.cross(Vector3.UP).normalized()*.65
        target = camera.global_position + (solar_direction.rotated(Vector3.UP,.24)-Vector3.UP*.15).normalized()*100
        camera.fov = 65.0
    elif shot == "urban":
        camera.global_position = center-forward*12.5+right*5.5+Vector3.UP*3.5
        target += forward*5.0
        camera.fov = 58.0
    elif shot == "forest":
        camera.global_position = center+forward*9.0+right*5.5+Vector3.UP*2.2
        target += Vector3.UP*.35
        camera.fov = 52.0
    else:
        camera.global_position = center-forward*10.0-right*6.0+Vector3.UP*2.8
        target += forward*2.5
        camera.fov = 55.0
    camera.look_at(target)
    host.sync_preview_camera_lights()
    # Fixed engine FPS makes shader TIME repeatable across the separate pipeline runs.
    # Settle native shadow, sky radiance and particle resources without advancing gameplay.
    for frame in 120:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if image.get_size() != Vector2i(2560,1440) or image.save_png(output+".png") != OK:
        push_error("Cannot save native-resolution comparison image")
        quit(1)
        return
    var race: Dictionary = host.get_competition_state()
    var metadata := {"pipeline":pipeline,"shot":shot,"viewport":[2560,1440],
        "simulation_ticks":host.get_simulation_ticks(),"race_ticks":race.get("ticks"),
        "race_time":race.get("time"),"vehicle_position":components(p),
        "vehicle_heading":host.get_vehicle_heading(),"camera_position":components(camera.global_position),
        "camera_target":components(target),"fov":camera.fov,"graphics":host.get_graphics_state()}
    var file := FileAccess.open(output+".json",FileAccess.WRITE)
    file.store_string(JSON.stringify(metadata,"  "))
    file.close()
    root.remove_child(host)
    host.free()
    await create_timer(.2).timeout
    print("ROADWARS_PROMO_CAPTURE_OK")
    quit(0)
