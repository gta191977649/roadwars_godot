extends SceneTree
func _initialize() -> void: call_deferred("run")
func capture(out: String,label: String) -> Image:
    for i in 16:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    image.save_png(out.path_join(label+".png"))
    return image
func delta(a: Image,b: Image) -> float:
    var sum := 0.
    var count := 0
    for y in range(0,a.get_height(),3):
        for x in range(0,a.get_width(),3):
            sum += absf(a.get_pixel(x,y).get_luminance()-b.get_pixel(x,y).get_luminance())
            count += 1
    return sum/count
func run() -> void:
    var out: String = OS.get_cmdline_user_args()[-1]
    DirAccess.make_dir_recursive_absolute(out)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    host.competition_test_step(.1,true)
    var world: Node3D = host.get_node("Presentation")
    var rig: Node3D = world.get_node("StationSkylight")
    var camera: Camera3D = world.get_node("Camera")
    var roofs := get_nodes_in_group("station_glass_roofs")
    var ok: bool = roofs.size()==5 and rig.openings.size()==5
    var roof: MeshInstance3D = roofs[1]
    var bounds: AABB = roof.global_transform*roof.get_aabb()
    camera.global_position = bounds.get_center()+Vector3(0,-6,8)
    camera.look_at(bounds.get_center()+Vector3(0,.4,-5))
    host.sync_preview_camera_lights()
    var lit := await capture(out,"glass-rays")
    var active := 0
    for entry in rig.openings:
        if entry.volume.visible: active += 1
    ok = active==1 and ok
    rig.ray_quality = 0
    var clear := await capture(out,"glass-no-rays")
    var response := delta(lit,clear)
    print("STATION_GLASS roofs=",roofs.size()," active_volumes=",active," ray_delta=",response)
    var roof_material := roof.get_active_material(0) as ShaderMaterial
    roof_material.set_shader_parameter("station_pane_opacity",.22)
    roof_material.set_shader_parameter("station_frost",0.)
    var unfrosted := await capture(out,"glass-clear-reference")
    var frost_response := delta(clear,unfrosted)
    print("STATION_FROST pixel_delta=",frost_response)
    ok = frost_response>.01 and ok
    roof_material.set_shader_parameter("station_frost",1.)
    roof_material.set_shader_parameter("station_pane_opacity",1.)
    var opaque := await capture(out,"glass-opaque-reference")
    var transmission := delta(clear,opaque)
    roof_material.set_shader_parameter("station_pane_opacity",.72)
    print("STATION_TRANSPARENCY pixel_delta=",transmission)
    ok = transmission>.001 and ok
    # An opaque object near the eye must clip the volume rather than receive a
    # full-screen overlay of rays from the opening behind it.
    var blocker := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(8,8,.15)
    blocker.mesh = box
    var black := StandardMaterial3D.new()
    black.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    black.albedo_color = Color.BLACK
    blocker.material_override = black
    world.add_child(blocker)
    blocker.global_transform = camera.global_transform
    blocker.position -= camera.global_basis.z*maxf(camera.near+.3,1.5)
    var blocked_clear := await capture(out,"occluded-no-rays")
    rig.ray_quality = 1
    var blocked_rays := await capture(out,"occluded-rays")
    var occluded_response := delta(blocked_clear,blocked_rays)
    print("STATION_OCCLUSION ray_delta=",occluded_response)
    ok = occluded_response<response*.2 and ok
    blocker.free()
    camera.global_position = bounds.get_center()+Vector3(0,-6,16)
    camera.look_at(bounds.get_center()+Vector3(0,-6,-15))
    host.sync_preview_camera_lights()
    await capture(out,"station-daylight")
    for entry in rig.openings:
        var image: Image = entry.map.get_image()
        var dark := 0
        var open := 0
        var outside := 0.
        for y in range(0,image.get_height(),3):
            for x in range(0,image.get_width(),3):
                var value := image.get_pixel(x,y)
                dark += int(value.r<.02)
                open += int(value.r>.4)
                outside += value.r*value.b
        print("STATION_MASK frame=",dark," panes=",open," exterior_transmission=",outside)
        ok = dark>0 and open>0 and ok
    ok = response>.00001 and ok
    for i in 3:
        host.restart_smoke_scene()
        host.competition_test_step(.1,true)
        ok = get_nodes_in_group("station_glass_roofs").size()==5 and ok
    host.graphics_test_apply({"pipeline":0,"preset":1},false)
    host.restart_smoke_scene()
    host.competition_test_step(.1,true)
    ok = not host.get_node("Presentation").has_node("StationSkylight") and ok
    root.remove_child(host)
    host.free()
    if not ok: push_error("Station glass or aperture rays regression failed")
    else: print("STATION_SKYLIGHT_OK")
    quit(0 if ok else 1)
