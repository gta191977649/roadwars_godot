extends SceneTree
# Isolate the real Enhanced solar pass at the requested race resolution.
func _initialize() -> void: call_deferred("run")
func frames(count: int) -> void:
    for i in count:
        await process_frame
        await RenderingServer.frame_post_draw
func measure() -> Dictionary:
    await frames(45)
    var samples: Array[float] = []
    for i in 120:
        await frames(1)
        samples.append(RenderingServer.viewport_get_measured_render_time_gpu(root.get_viewport_rid()))
    samples.sort()
    var total := 0.0
    for value in samples: total += value
    return {"gpu_mean_ms":total/samples.size(),"gpu_p99_ms":samples[118],"gpu_max_ms":samples[-1]}
func run() -> void:
    var output := ""
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--sun-output="): output = arg.trim_prefix("--sun-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    if not host.graphics_test_apply({"pipeline":1,"preset":1},false): quit(1); return
    host.restart_smoke_scene()
    root.size = Vector2i(2560,1440)
    Engine.max_fps = 120
    DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
    RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(),true)
    for i in 300: host.competition_test_step(1.0/60.0,true)
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var sun: DirectionalLight3D = world.get_node("Sun")
    var overlay: MeshInstance3D = camera.get_node("SunShafts")
    camera.position = Vector3(0,150,0)
    camera.look_at(camera.position+sun.global_basis.z.normalized())
    var result := {}
    for phase in ["open","blocked","behind","disabled_control"]:
        var blocker: MeshInstance3D
        overlay.visible = phase != "disabled_control"
        camera.look_at(camera.position+(-sun.global_basis.z.normalized() if phase == "behind" else sun.global_basis.z.normalized()))
        if phase == "behind": camera.look_at(camera.position-sun.global_basis.z.normalized())
        if phase == "blocked":
            blocker = MeshInstance3D.new()
            var box := BoxMesh.new()
            box.size = Vector3(1.6,1.6,.4)
            blocker.mesh = box
            camera.add_child(blocker)
            blocker.position = Vector3(0,0,-12)
        result[phase] = await measure()
        var image := root.get_texture().get_image()
        result[phase]["luminance"] = image.get_pixel(image.get_width()/2,image.get_height()/2).get_luminance()
        image.save_png(output.trim_suffix(".json")+"_"+phase+".png")
        if is_instance_valid(blocker): blocker.free()
    root.remove_child(host)
    host.free()
    await create_timer(.2).timeout
    var file := FileAccess.open(output,FileAccess.WRITE)
    file.store_string(JSON.stringify(result));file.close()
    print("ROADWARS_SUN_PROFILE_OK ",result)
    quit(0)
