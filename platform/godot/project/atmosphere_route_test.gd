extends SceneTree

func _initialize():
    call_deferred("run")

func run():
    root.unfocusable = true
    var args := OS.get_cmdline_user_args()
    if args.is_empty() or not args[-1].is_absolute_path():
        push_error("Supply an absolute capture directory as the last user argument")
        quit(2)
        return
    var out: String = args[-1]
    if DirAccess.make_dir_recursive_absolute(out) != OK:
        push_error("Cannot create capture directory "+out)
        quit(2)
        return
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var viewport := root.get_viewport_rid()
    RenderingServer.viewport_set_measure_render_time(viewport,true)
    if "--detail" in args:
        var passed := await detail(host,out)
        root.remove_child(host)
        host.free()
        if passed: print("ATMOS_DETAIL_OK")
        quit(0 if passed else 1)
        return
    var timings_only := "--timings" in args
    var warmup := 120 if timings_only else 30
    var ticks := warmup + (240 if timings_only else 90)
    for quality in [1,2]:
        host.graphics_test_apply({"pipeline":1,"preset":quality},false)
        host.restart_smoke_scene()
        host.set_camera_view_for_test(1)
        var samples := PackedFloat32Array()
        for tick in range(ticks):
            if not host.competition_test_step(1.0/60.0,true):
                push_error("Race step failed at tick %d" % tick)
                quit(1)
                return
            await process_frame
            await RenderingServer.frame_post_draw
            if tick>=warmup: samples.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
            if not timings_only and tick in [30,60,90,119]:
                var path := out.path_join("q%d-%03d.png"%[quality,tick])
                if root.get_texture().get_image().save_png(path) != OK:
                    push_error("Cannot save "+path)
                    quit(1)
                    return
        samples.sort()
        print("ROUTE_GPU ",quality," ",root.size," median=",samples[samples.size()/2]," p95=",samples[ceili(.95*samples.size())-1])
    root.remove_child(host)
    host.free()
    print("ATMOS_ROUTE_OK")
    quit()

func frame(path: String, settle := 1):
    for i in settle:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image().save_png(path) == OK

func detail(host, out: String) -> bool:
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    for i in 90:
        if not host.competition_test_step(.1,true): return false
    var world: Node3D = host.get_node("Presentation")
    var cam: Camera3D = world.get_node("Camera")
    var settings: Dictionary = host.classic_graphics_debug({})
    var track: String = settings.track.to_lower()
    var initial := cam.global_transform
    if track == "jackknife":
        # Below the recovered road tunnel roof, looking along its original longitudinal axis.
        var cover: Image
        var bounds := Vector4()
        for mesh in world.find_children("*","MeshInstance3D",true,false):
            if not mesh.mesh or mesh.mesh.get_surface_count()==0: continue
            var mat=mesh.mesh.surface_get_material(0)
            if not mat is ShaderMaterial or not mat.get_shader_parameter("has_cover"): continue
            cover=mat.get_shader_parameter("cover_map").get_image()
            bounds=mat.get_shader_parameter("cover_bounds")
            break
        if not cover: return false
        var x := int((-930.0-bounds.x)*bounds.z*cover.get_width())
        var z := int((277.0-bounds.y)*bounds.w*cover.get_height())
        var interval := cover.get_pixel(x,z)
        print("TUNNEL_COLUMN floor=",interval.r," roof=",interval.g," shelter=",interval.b)
        if interval.r> -5.9 or interval.g<0 or interval.b<.95: return false
        # Move through the portal in the same direction as the tunnel's road axis.
        for i in 40:
            var along := lerpf(-747,-680,i/39.0)
            cam.global_position=Vector3(along,lerpf(-3.3,2.3,i/39.0),265)
            cam.look_at(cam.global_position+Vector3(25,1,0))
            if not await frame(out.path_join("portal-%03d.png"%i),2): return false
    elif track == "mountain run":
        cam.global_transform=initial
        cam.rotate_object_local(Vector3.RIGHT,.14)
        if not await frame(out.path_join("ridge.png"),12): return false
        host.classic_graphics_debug({"Show sky aperture":true})
        if not await frame(out.path_join("aperture.png"),8): return false
        host.classic_graphics_debug({"Show sky aperture":false})
        for i in 40:
            cam.global_transform=initial
            cam.rotate_y(lerpf(-.38,.38,i/39.0))
            cam.rotate_object_local(Vector3.RIGHT,.14)
            if not await frame(out.path_join("ridge-%03d.png"%i),2): return false
    elif track == "venom beach":
        cam.global_position+=Vector3.UP*10
        var sun: DirectionalLight3D=world.get_node("Sun")
        cam.look_at(cam.global_position+sun.global_basis.z)
        if not await frame(out.path_join("solar.png"),12): return false
        cam.global_transform=initial
        for i in 1800:
            if not host.competition_test_step(1.0/60.0,false): return false
        var race: Dictionary=host.get_competition_state()
        print("FIRE_LOADOUT ",race.loadouts.back()," ammo=",race.weapon_ammunition)
        var captured_fire := false
        for tick in 250:
            var slot := (tick/60)%3
            if not host.competition_weapon_test_step(1.0/60.0,slot,false): return false
            if tick%60==0: print("FIRE_STEP ",slot," ammo=",host.get_competition_state().weapon_ammunition)
            for lamp in world.get_node("WeatherLights").fire:
                if lamp.visible:
                    print("LIVE_FIRE slot=",slot," energy=",lamp.light_energy," range=",lamp.omni_range)
                    var point: Vector3=lamp.global_position
                    cam.global_position=point+Vector3(3.0,3.5,5.0)
                    cam.look_at(point-Vector3.UP*.5)
                    if not await frame(out.path_join("fire.png"),8): return false
                    lamp.hide()
                    if not await frame(out.path_join("fire-off.png"),8): return false
                    lamp.show()
                    captured_fire=true
                    break
            if captured_fire: break
        if not captured_fire: return false
    return true
