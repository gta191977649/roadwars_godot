extends SceneTree

func _initialize() -> void: call_deferred("run")

func settle() -> void:
    for i in 24:
        await process_frame
        await RenderingServer.frame_post_draw

func luminance() -> float:
    var frame := root.get_texture().get_image()
    var center := frame.get_size()/2
    var value := 0.0
    for y in range(-45,45,3):
        for x in range(-45,45,3): value += frame.get_pixelv(center+Vector2i(x,y)).get_luminance()
    return value

func run() -> void:
    root.unfocusable = true
    var out := OS.get_cmdline_user_args()[-1]
    DirAccess.make_dir_recursive_absolute(out)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    var world: Node3D = host.get_node("Presentation")
    # This detached diagnostic volume is not registered in the native pool's
    # visibility budget. Enable its shared integration grid explicitly.
    world.get_node("Environment").environment.volumetric_fog_enabled = true
    var camera: Camera3D = world.get_node("Camera")
    var at := Vector3(0,200,-10)
    camera.position = at+Vector3.BACK*10
    camera.look_at(at)
    var sources: Array[Node] = host.find_children("SmokeFog_*","FogVolume",true,false)
    if sources.is_empty():
        push_error("Native smoke volumes were not allocated")
        quit(1)
        return
    var source := sources[0] as FogVolume
    var smoke := FogVolume.new()
    smoke.shape = RenderingServer.FOG_VOLUME_SHAPE_ELLIPSOID
    smoke.size = Vector3(6,4,6)
    smoke.position = at
    smoke.material = source.material.duplicate()
    smoke.material.set_shader_parameter("puff_colour",Vector3(.55,.58,.62))
    smoke.material.set_shader_parameter("puff_properties",Vector4(.4,.55,2,0))
    root.add_child(smoke)
    var wall := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(25,20,.2)
    wall.mesh = box
    var dark := StandardMaterial3D.new()
    dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    dark.albedo_color = Color(.025,.025,.025)
    wall.material_override = dark
    wall.position = at+Vector3.FORWARD*4
    root.add_child(wall)
    smoke.hide()
    await settle()
    var base := luminance()
    smoke.show()
    await settle()
    var full := luminance()-base
    root.get_texture().get_image().save_png(out.path_join("full.png"))
    var lamp := OmniLight3D.new()
    lamp.omni_range = 10
    lamp.light_energy = 12
    lamp.light_color = Color(1,.75,.46)
    lamp.position = at+Vector3(-2,1.5,1)
    root.add_child(lamp)
    await settle()
    var illuminated := luminance()-base
    root.get_texture().get_image().save_png(out.path_join("lit.png"))
    lamp.hide()
    wall.position = at
    await settle()
    var partial := luminance()-base
    wall.position = at+Vector3.BACK*4
    await settle()
    var blocked := luminance()-base
    root.get_texture().get_image().save_png(out.path_join("blocked.png"))
    print("NATIVE_SMOKE full=",full," partial=",partial," blocked=",blocked," lit=",illuminated)
    var passed := full>1 and partial>0 and partial<full and absf(blocked)<full*.08 and illuminated>full*1.05
    smoke.free()
    wall.free()
    lamp.free()
    source = null
    sources.clear()
    host.free()
    await settle()
    if not passed:
        push_error("Native froxel smoke depth or local lighting failed")
        quit(1)
        return
    print("ROADWARS_NATIVE_SMOKE_OK")
    quit()
