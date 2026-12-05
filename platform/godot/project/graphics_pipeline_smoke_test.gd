extends SceneTree

func _initialize() -> void:
    call_deferred("run_test")

func run_test() -> void:
    root.unfocusable = true
    var output := ""
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--pipeline-output="):
            output = arg.trim_prefix("--pipeline-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.notification(MainLoop.NOTIFICATION_APPLICATION_FOCUS_OUT)
    var viewport := root.get_viewport_rid()
    RenderingServer.viewport_set_measure_render_time(viewport, true)
    if "--expect-enhanced" in OS.get_cmdline_user_args() and (host.get_graphics_state().pipeline != 1
            or host.get_graphics_state().shadows != 2 or not host.get_node("Presentation/Sun").shadow_enabled):
        push_error("Saved cinematic pipeline did not survive process restart")
        quit(1)
        return
    var cases := [-1, 1]
    if "--benchmark" in OS.get_cmdline_user_args():
        cases = [-1, 0, 1, 2]
    var audit := "--atmosphere-audit" in OS.get_cmdline_user_args()
    if audit:
        cases = [-1, 1, 2, 1, 1]
    var reference_cameras: Array[Transform3D] = []
    var captured := {}
    var reference_views: Array[Transform3D] = []
    for level in cases:
        if not host.graphics_test_apply({"pipeline": int(level >= 0), "preset": maxi(level, 0),
                "vsync": false, "fps_limit": 0}, false):
            push_error("Could not select graphics pipeline")
            quit(1)
            return
        host.restart_smoke_scene()
        for step in range(120):
            if not host.competition_test_step(0.1, true):
                push_error("Competition warmup failed")
                quit(1)
                return
        host.set_camera_view_for_test(1)
        var world = host.get_node("Presentation")
        if world.get_node("Sun").shadow_enabled != (level >= 0):
            push_error("Race did not use the selected pipeline")
            quit(1)
            return
        var lamps: Array = world.find_children("*", "OmniLight3D", true, false)
        if lamps.size() != maxi(level, 0) * 4:
            push_error("Local light budget mismatch")
            quit(1)
            return
        var city := "--race-track=city assault" in Array(OS.get_cmdline_user_args()).map(func(arg): return arg.to_lower())
        if level > 0 and city:
            if not is_equal_approx(world.get_node("Sun").rotation_degrees.x, -32.0):
                push_error("City Assault did not select its authored lighting")
                quit(1)
                return
            if not lamps.any(func(lamp): return lamp.visible):
                push_error("No track fixture lit the City Assault driving section")
                quit(1)
                return
        var times := PackedFloat64Array()
        var gpu := PackedFloat64Array()
        var last := Time.get_ticks_usec()
        var measured_frames := 600 if "--benchmark" in OS.get_cmdline_user_args() else 100
        var frame := 0
        var measured_start := 0
        var longest_ms := 0.0
        var slow_position := Vector3.ZERO
        var simulation_delta := 1.0/60.0
        var long_run: bool = audit and level == 1
        while frame < 30 + measured_frames or (long_run and Time.get_ticks_usec()-measured_start < 60000000):
            if not host.competition_test_step(simulation_delta, true):
                push_error("Driving step failed")
                quit(1)
                return
            await process_frame
            await RenderingServer.frame_post_draw
            var now := Time.get_ticks_usec()
            if frame >= 30:
                var interval := (now-last)/1000.0
                times.append(interval)
                if interval > longest_ms:
                    longest_ms = interval
                    slow_position = host.get_vehicle_position()
                gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
            if frame == 29:
                measured_start = now
            if long_run:
                simulation_delta = clampf((now-last)/1000000.0, 0.0001, 0.1)
            last = now
            frame += 1
        times.sort()
        gpu.sort()
        var slowest_mean := 0.0
        var slowest_count := maxi(1, ceili(times.size() * 0.01))
        for i in range(slowest_count):
            slowest_mean += times[-1 - i] / slowest_count
        print("PIPELINE_TIMING ", level, " ", RenderingServer.get_video_adapter_name(),
                " ", root.size, " median GPU ms ", gpu[gpu.size()/2],
                " 1% low FPS ", 1000.0 / slowest_mean)
        print("PIPELINE_TAIL ", level, " GPU p99 ms ",gpu[mini(gpu.size()-1,floori(.99*gpu.size()))],
                " longest frame ms ",longest_ms," vehicle ",slow_position)
        if not output.is_empty() and not captured.has(level) and (level in [-1, 1] or audit):
            captured[level] = true
            host.restart_smoke_scene()
            for step in range(120):
                if not host.competition_test_step(0.1, true):
                    quit(1)
                    return
            host.set_camera_view_for_test(1)
            for shot in range(12):
                for step in range(5):
                    if not host.competition_test_step(1.0 / 60.0, true):
                        quit(1)
                        return
                var camera: Camera3D = root.get_camera_3d()
                if level < 0:
                    reference_cameras.append(camera.global_transform)
                else:
                    camera.global_transform = reference_cameras[shot]
                await process_frame
                await RenderingServer.frame_post_draw
                if root.get_texture().get_image().save_png("%s_%d_%02d.png" % [output, level, shot]) != OK:
                    quit(1)
                    return
            for section in range(3):
                for step in range(75):
                    if not host.competition_test_step(0.1, true):
                        quit(1)
                        return
                var view: Camera3D = root.get_camera_3d()
                if section == 1:
                    var target: Vector3 = host.get_vehicle_position()
                    target.z = -target.z
                    view.global_position = target + view.global_transform.basis.x * 3.5 + view.global_transform.basis.z * 1.8 + Vector3.UP * 1.3
                    view.look_at(target + Vector3.UP * 0.55)
                if level < 0:
                    reference_views.append(view.global_transform)
                else:
                    view.global_transform = reference_views[section]
                await process_frame
                await RenderingServer.frame_post_draw
                if root.get_texture().get_image().save_png("%s_%d_view%d.png" % [output, level, section]) != OK:
                    quit(1)
                    return
    root.remove_child(host)
    if host.get_live_rids() != 0:
        push_error("Race pipeline retained render resources")
        quit(1)
        return
    host.free()
    print("ROADWARS_GRAPHICS_PIPELINE_OK")
    quit()
