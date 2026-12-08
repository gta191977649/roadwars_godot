extends SceneTree

func _initialize() -> void: call_deferred("run")

func frames(count: int) -> void:
    for i in count:
        await process_frame
        await RenderingServer.frame_post_draw

func measure(label: String, out: String) -> Dictionary:
    await frames(35)
    var times: Array[float] = []
    for i in 75:
        await frames(1)
        times.append(RenderingServer.viewport_get_measured_render_time_gpu(root.get_viewport_rid()))
    times.sort()
    root.get_texture().get_image().save_png(out.path_join(label+".png"))
    var result := {"case":label,"gpu_median_ms":times[37],"gpu_p95_ms":times[71]}
    print("PARTICLE_PERF ",result)
    return result

func run() -> void:
    var out := OS.get_cmdline_user_args()[-1]
    DirAccess.make_dir_recursive_absolute(out)
    root.unfocusable = true
    var resolution := Vector2i(1920,1080)
    var preset := 2
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--particle-resolution="):
            var dimensions := argument.trim_prefix("--particle-resolution=").split("x")
            resolution = Vector2i(int(dimensions[0]),int(dimensions[1]))
        if argument.begins_with("--particle-preset="):
            preset = argument.trim_prefix("--particle-preset=").to_int()
    root.size = resolution
    Engine.max_fps = 0
    DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":preset,"render_scale":1.0,"vsync":false},false)
    host.restart_smoke_scene()
    for i in 80: host.competition_test_step(.1,true)
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    camera.position = Vector3(0,200,0)
    camera.look_at(Vector3(0,200,-20))
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    var weather = world.get_node("WeatherLights")
    weather.set_process(false)
    var pool: GPUParticles3D
    for node in world.find_children("*","GPUParticles3D",true,false):
        node.hide()
        var mat := node.material_override as ShaderMaterial
        if mat and mat.shader.code.contains("if (medium == 0) medium = 1;"): pool = node
    if not pool:
        push_error("Native volume pool missing")
        quit(1)
        return
    var proc := pool.process_material as ShaderMaterial
    # Direct slot writes bypass native FogVolume updates; this isolates the
    # ray-marched fallback. profile_2k120 measures the actual native smoke path.
    pool.material_override.set_shader_parameter("froxel_smoke",false)
    var positions := PackedVector4Array()
    var colors := PackedVector4Array()
    var data := PackedVector4Array()
    positions.resize(pool.amount)
    colors.resize(pool.amount)
    data.resize(pool.amount)
    pool.visibility_aabb = AABB(Vector3(-100,100,-200),Vector3(200,200,240))
    pool.emitting = true
    RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(),true)
    var results: Array[Dictionary] = []
    print("PARTICLE_SETTINGS ",resolution," preset=",preset," particles=",min(128,pool.amount),
          " adapter=",RenderingServer.get_video_adapter_name())
    results.append(await measure("clear",out))
    for scenario in ["overlap","distant","fading"]:
        for i in min(128,pool.amount):
            var x := float(i%8)-3.5
            var y := float((i/8)%4)-1.5
            var z := float(i/32)
            positions[i] = Vector4(x*1.8,200+y*1.4,-9-z*3,1)
            if scenario == "distant": positions[i] = Vector4(x*9,200+y*7,-65-z*12,1)
            colors[i] = Vector4(.58,.55,.49,.13 if scenario == "fading" else .56)
            data[i] = Vector4(4,0,0,4)
        proc.set_shader_parameter("slot_position",positions)
        proc.set_shader_parameter("slot_color",colors)
        proc.set_shader_parameter("slot_data",data)
        pool.show()
        RenderingServer.particles_request_process(pool.get_base())
        results.append(await measure(scenario,out))
        pool.hide()
    var environment: Environment = world.get_node("Environment").environment
    environment.volumetric_fog_enabled = true
    environment.volumetric_fog_density = 0.0
    var mist := FogVolume.new()
    mist.size = Vector3(180,40,180)
    mist.position = Vector3(0,200,-70)
    mist.material = weather.mist_material
    mist.material.set_shader_parameter("density",.025)
    mist.material.set_shader_parameter("bank_depth",12.0)
    mist.material.set_shader_parameter("base_height",200.0)
    root.add_child(mist)
    for grid in [Vector2i(160,64),Vector2i(96,64),Vector2i(64,48)]:
        RenderingServer.environment_set_volumetric_fog_volume_size(grid.x,grid.y)
        results.append(await measure("fog-%dx%d" % [grid.x,grid.y],out))
    FileAccess.open(out.path_join("timings.json"),FileAccess.WRITE).store_string(JSON.stringify(results,"  "))
    mist.free()
    host.free()
    proc = null
    environment = null
    await frames(3)
    print("ROADWARS_PARTICLE_PERFORMANCE_OK")
    quit()
