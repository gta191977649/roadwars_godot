extends SceneTree

func _initialize() -> void: call_deferred("run")

func frames(count: int) -> void:
    for i in count:
        await process_frame
        await RenderingServer.frame_post_draw

func measure() -> Dictionary:
    await frames(45)
    var gpu: Array[float] = []
    var wall: Array[float] = []
    var previous := Time.get_ticks_usec()
    for i in 90:
        await frames(1)
        var now := Time.get_ticks_usec()
        wall.append(float(now-previous)/1000.0)
        previous = now
        gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(root.get_viewport_rid()))
    gpu.sort()
    wall.sort()
    var total := 0.0
    for value in gpu: total += value
    return {"gpu_mean_ms":total/gpu.size(),"gpu_p99_ms":gpu[-2],"wall_p99_ms":wall[-2]}

func run() -> void:
    var out := OS.get_cmdline_user_args()[-1]
    DirAccess.make_dir_recursive_absolute(out)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":2,"render_scale":1.0,"aa":3,"vsync":false},false)
    host.restart_smoke_scene()
    for i in 300: host.competition_test_step(1.0/60.0,true)
    root.size = Vector2i(2560,1440)
    Engine.max_fps = 0
    Engine.time_scale = 0.0
    DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(),true)
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var sun: DirectionalLight3D = world.get_node("Sun")
    var overlay: MeshInstance3D = camera.get_node("SunShafts")
    var material := overlay.mesh.surface_get_material(0) as ShaderMaterial
    await frames(3)
    var rebuilds := -1
    if overlay.has_method("configure_rays") and overlay.get("field_supported"):
        if overlay.get("field_steps") != Vector2i(320,180):
            push_error("Solar field pitch does not match the native 1440p target")
            quit(1)
            return
        rebuilds = int(overlay.get("grid_rebuilds"))
    var direction := sun.global_basis.z.normalized()
    var slats := Node3D.new()
    camera.add_child(slats)
    var dark := StandardMaterial3D.new()
    dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    dark.albedo_color = Color(.02,.02,.02)
    for x in [-1.6,-.8,0.0,.8,1.6]:
        var mesh := MeshInstance3D.new()
        var box := BoxMesh.new()
        box.size = Vector3(.16,8.0,.1)
        mesh.mesh = box
        mesh.material_override = dark
        slats.add_child(mesh)
        mesh.position = Vector3(x,0,-8)
    var result := {"resolution":[2560,1440],"render_scale":1.0,"cases":[]}
    for scene in ["open","strut_occlusion","canyon"]:
        slats.visible = scene == "strut_occlusion"
        camera.global_position = Vector3(-471,34.3,-80.18) if scene == "canyon" else Vector3(0,180,0)
        camera.look_at(camera.global_position+(direction-Vector3.UP*.2).normalized()*100.0)
        camera.fov = 70
        host.sync_preview_camera_lights()
        # Interleave controls to expose drift from external GPU load.
        for mode in ["off","40","64","off"]:
            overlay.visible = mode != "off"
            material.set_shader_parameter("ray_samples",64 if mode == "64" else 40)
            var timing := await measure()
            timing["scene"] = scene
            timing["mode"] = mode
            result.cases.append(timing)
            print("GODRAYS_PERF ",timing)
            if mode == "64": root.get_texture().get_image().save_png(out.path_join(scene+".png"))
    var file := FileAccess.open(out.path_join("timings.json"),FileAccess.WRITE)
    file.store_string(JSON.stringify(result,"  "))
    file.close()
    if rebuilds >= 0 and int(overlay.get("grid_rebuilds")) != rebuilds:
        push_error("Solar field mesh was rebuilt while rendering ordinary frames")
        quit(1)
        return
    host.free()
    var deadline := Time.get_ticks_msec()+300
    while Time.get_ticks_msec()<deadline: await process_frame
    print("GODRAYS_PERFORMANCE_OK")
    quit()
