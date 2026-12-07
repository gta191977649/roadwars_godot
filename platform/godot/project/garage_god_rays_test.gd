extends SceneTree

var host: Node
var output := ""

func _initialize() -> void:
    call_deferred("run")

func frame(label: String) -> Image:
    for i in 10:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if not output.is_empty(): image.save_png(output.path_join(label+".png"))
    return image

func gain(off: Image, on: Image, rect: Rect2) -> float:
    var total := 0.0
    var count := 0
    for y in range(int(rect.position.y*on.get_height()),int(rect.end.y*on.get_height()),2):
        for x in range(int(rect.position.x*on.get_width()),int(rect.end.x*on.get_width()),2):
            total += on.get_pixel(x,y).get_luminance()-off.get_pixel(x,y).get_luminance()
            count += 1
    return total/maxi(count,1)

func verify() -> bool:
    host.graphics_test_apply({"pipeline":1,"preset":1,"glow":0,"shafts":1},false)
    if not host.preview_frontend_screen("modify_vehicle",3.0,""): return false
    var rays := host.find_child("GodRays",true,false) as MeshInstance3D
    var sun := host.find_child("ExteriorSun",true,false) as SpotLight3D
    if not rays or not sun or host.find_child("SunShaft",true,false): return false
    var material := rays.material_override as ShaderMaterial
    print("GARAGE_RAY_STATE local=",material.get_shader_parameter("local_source")," samples=",material.get_shader_parameter("ray_samples")," visible=",rays.visible," layers=",rays.layers)
    if not material.get_shader_parameter("local_source") or material.get_shader_parameter("ray_samples") != 40: return false
    if "source_mask" not in material.shader.code or "streaks" in material.shader.code: return false
    # Main camera only, excluded from the room reflection probe.
    if rays.layers != 4: return false
    var on := await frame("garage-rays-on")
    host.graphics_test_apply({"shafts":0},false)
    if rays.visible: return false
    var off := await frame("garage-rays-off")
    var response := gain(off,on,Rect2(.20,.02,.60,.46))
    print("GARAGE_GOD_RAYS_GAIN ",response)
    if response < .001: return false
    host.graphics_test_apply({"shafts":2},false)
    if not rays.visible or material.get_shader_parameter("ray_samples") != 64: return false
    # Cover the actual skylight with opaque geometry. The common depth mask must
    # close the local source even though its light origin is above the screen.
    var roof: Node
    for node in host.find_children("*","Node3D",true,false):
        if String(node.name).to_lower() == "roof":
            roof = node
            break
    if not roof: return false
    var meshes := roof.find_children("*","MeshInstance3D",false,false)
    if meshes.is_empty(): return false
    var bounds: AABB = meshes[0].global_transform*meshes[0].get_aabb()
    var blocker := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(bounds.size.x+.5,.10,bounds.size.z+.5)
    blocker.mesh = box
    host.get_node("Presentation").add_child(blocker)
    blocker.global_position = bounds.get_center()-Vector3(0,.16,0)
    blocker.global_position.y = bounds.position.y-.16
    var blocked_on := await frame("garage-rays-blocked")
    host.graphics_test_apply({"shafts":0},false)
    var blocked_off := await frame("garage-blocked-off")
    var leak := absf(gain(blocked_off,blocked_on,Rect2(.20,.02,.60,.46)))
    print("GARAGE_GOD_RAYS_OCCLUSION ",leak)
    if leak > .001: return false
    blocker.free()
    host.graphics_test_apply({"glow":2,"shafts":1},false)
    var environment: Environment = host.find_child("Environment",true,false).environment
    if not environment.glow_enabled: return false
    var sky := host.find_child("ULSky",true,false)
    if not sky: return false
    var sky_meshes := sky.find_children("*","MeshInstance3D",true,false)
    if sky_meshes.is_empty() or sky_meshes[0].get_active_material(0).next_pass != null: return false
    if not host.preview_frontend_screen("modify_vehicle",3.0,"tires"): return false
    if host.find_child("GodRays",true,false): return false
    host.graphics_test_apply({"pipeline":0},false)
    host.preview_frontend_screen("modify_vehicle",3.0,"")
    return host.find_child("GodRays",true,false) == null and not environment.glow_enabled

func run() -> void:
    root.unfocusable = true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): output = arg.trim_prefix("--capture-output=")
    if not output.is_empty(): DirAccess.make_dir_recursive_absolute(output)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await verify()
    root.remove_child(host)
    ok = ok and host.get_live_rids() == 0
    host.free()
    await process_frame
    print("ROADWARS_GARAGE_GOD_RAYS_OK" if ok else "ROADWARS_GARAGE_GOD_RAYS_FAILED")
    quit(0 if ok else 1)
