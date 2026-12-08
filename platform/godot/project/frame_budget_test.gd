extends SceneTree

func _initialize() -> void: call_deferred("run")

func run() -> void:
    root.unfocusable = true
    root.size = Vector2i(2560,1440)
    var out := ""
    var count := 1800
    var duration := 30.0
    var fps_limit := 120
    var hide_particles := "--budget-no-particles" in OS.get_cmdline_user_args()
    var diagnose := "--budget-diagnose" in OS.get_cmdline_user_args()
    var no_fire_shadows := "--budget-no-fire-shadows" in OS.get_cmdline_user_args()
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--budget-output="): out = argument.trim_prefix("--budget-output=")
        if argument.begins_with("--budget-frames="): count = int(argument.trim_prefix("--budget-frames="))
        if argument.begins_with("--budget-seconds="): duration = float(argument.trim_prefix("--budget-seconds="))
        if argument.begins_with("--budget-fps="): fps_limit = int(argument.trim_prefix("--budget-fps="))
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1,"render_scale":1.0,"aa":0,"vsync":false,"fps_limit":0},false)
    host.restart_smoke_scene()
    var budgets := {}
    for pool in host.find_children("*","GPUParticles3D",true,false):
        var mat := pool.material_override as ShaderMaterial
        if mat and mat.get_shader_parameter("volume_steps") != null:
            var key := "froxel" if mat.get_shader_parameter("froxel_smoke") else "raymarch"
            budgets[key] = int(budgets.get(key,0))+1
    print("VOLUME_BUDGETS ",budgets)
    if no_fire_shadows:
        for lamp in host.find_children("CombatLight*","OmniLight3D",true,false): lamp.shadow_enabled = false
    Engine.max_fps = fps_limit
    DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
    RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(),true)
    var gpu: Array[float] = []
    var wall: Array[float] = []
    var peak_particles := 0
    var worst_gpu := 0.0
    var worst_media := {}
    var worst_passes: Array[Dictionary] = []
    var captured_spike := false
    var worst_smoke: Array[Dictionary] = []
    var last := Time.get_ticks_usec()
    var previous_step := last
    var measured_start := 0
    var tick := 0
    while wall.size()<count or Time.get_ticks_usec()-measured_start<duration*1000000.0:
        # Real race AI, combat, boost, particle uploads and render submission.
        # Warm the route for twelve simulation seconds before measurement.
        var step_time := Time.get_ticks_usec()
        var delta := .1 if tick < 120 else maxf(float(step_time-previous_step)/1000000.0,0.0)
        previous_step = step_time
        var slot := (tick/120)%3 if tick%120 == 0 else -1
        if not host.profile_competition_step(delta,true,slot,tick%90 == 0):
            push_error("Race step failed")
            quit(1)
            return
        if hide_particles: host.set_particles_visible(false)
        await process_frame
        await RenderingServer.frame_post_draw
        var now := Time.get_ticks_usec()
        if tick == 179: measured_start = now
        if tick >= 180:
            wall.append(float(now-last)/1000.0)
            gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(root.get_viewport_rid()))
            if diagnose and gpu[-1] > 18.0 and not captured_spike:
                captured_spike = true
                root.get_texture().get_image().save_png(out+"-spike.png")
                for node in host.find_children("*","GPUParticles3D",true,false):
                    if node.is_visible_in_tree():
                        print("SPIKE_POOL ",node.get_path()," amount=",node.amount," shader=",node.material_override.shader.code.substr(0,180))
                print("SPIKE_TIME ",host.get_competition_state().get("time",0))
            if diagnose and gpu[-1] > worst_gpu:
                worst_gpu = gpu[-1]
                worst_media = {}
                worst_smoke = []
                worst_passes = []
                var rd := RenderingServer.get_rendering_device()
                for i in rd.get_captured_timestamps_count():
                    worst_passes.append({"name":rd.get_captured_timestamp_name(i),
                        "gpu_ns":rd.get_captured_timestamp_gpu_time(i)})
                for node in host.find_children("*","GPUParticles3D",true,false):
                    if not node.is_visible_in_tree(): continue
                    var proc := node.process_material as ShaderMaterial
                    var data: PackedVector4Array = proc.get_shader_parameter("slot_data")
                    var colors: PackedVector4Array = proc.get_shader_parameter("slot_color")
                    var positions: PackedVector4Array = proc.get_shader_parameter("slot_position")
                    for i in data.size():
                        if data[i].x > 0 and colors[i].w > 0:
                            var medium := int(data[i].w*.5)
                            worst_media[medium] = int(worst_media.get(medium,0))+1
                            if medium in [1,2,6,9]:
                                worst_smoke.append({"life":colors[i].w,"size":data[i].x,
                                    "optical":positions[i].w,"kind":medium,"custom":int(data[i].w)%2})
            peak_particles = maxi(peak_particles,host.get_tire_particle_count())
        last = now
        tick += 1
    count = wall.size()
    wall.sort()
    gpu.sort()
    var slow_count := maxi(1,ceili(count*.01))
    var slow_mean := 0.0
    for i in slow_count: slow_mean += wall[-1-i]/slow_count
    var over := 0
    var visible_dips := 0
    for ms in wall:
        if ms > 1000.0/120.0: over += 1
        if ms > 10.0: visible_dips += 1
    var smoke_nodes: Array[Node] = host.find_children("SmokeFog_*","FogVolume",true,false)
    var visible_smoke := 0
    var own_visible_smoke := 0
    var sample_smoke := {}
    for node in smoke_nodes:
        if node.is_visible_in_tree(): visible_smoke += 1
        if node.visible: own_visible_smoke += 1
        if diagnose and node.visible and sample_smoke.is_empty():
            sample_smoke = {"position":str(node.global_position),"size":str(node.size),
                "properties":str(node.material.get_shader_parameter("puff_properties"))}
    var result := {"adapter":RenderingServer.get_video_adapter_name(),"resolution":[root.size.x,root.size.y],
        "settings":host.get_graphics_state(),"frames":count,"peak_tire_slots":peak_particles,
        "gpu_median_ms":gpu[count/2],"gpu_p99_ms":gpu[ceili(count*.99)-1],
        "frame_median_ms":wall[count/2],"frame_p99_ms":wall[ceili(count*.99)-1],
        "frame_max_ms":wall[-1],"one_percent_low_fps":1000.0/slow_mean,
        "fps_limit":fps_limit,"capture_seconds":float(Time.get_ticks_usec()-measured_start)/1000000.0,
        "frames_over_10ms":visible_dips,"simulation_clock":"wall_time_60hz",
        "native_smoke_capacity":smoke_nodes.size(),"native_smoke_visible":visible_smoke,
        "own_visible_smoke":own_visible_smoke,"sample_smoke":sample_smoke,"budgets":budgets,
        "frames_over_budget":over,"worst_media":worst_media,"worst_passes":worst_passes,
        "worst_smoke":worst_smoke,"particles_hidden":hide_particles,
        "race_time":host.get_competition_state().get("time",0)}
    if diagnose: result["classic"] = host.classic_graphics_debug({})
    root.get_texture().get_image().save_png(out+".png")
    FileAccess.open(out+".json",FileAccess.WRITE).store_string(JSON.stringify(result,"  "))
    host.free()
    await process_frame
    await create_timer(.3).timeout
    print("FRAME_BUDGET ",JSON.stringify(result))
    print("ROADWARS_FRAME_BUDGET_OK")
    quit()
