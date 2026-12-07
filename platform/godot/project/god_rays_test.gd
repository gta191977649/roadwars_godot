extends SceneTree

var host: Node
var output := ""
var probe_material: ShaderMaterial
var probe_environment: Environment

func _initialize() -> void:
    call_deferred("run")

func frame() -> Image:
    # Test the spatial mask directly; restarting the temporal visibility filter
    # between toggles would compare different convergence times on fast GPUs.
    if probe_environment:
        probe_environment.background_mode = Environment.BG_COLOR
        probe_environment.background_color = Color(.008,.008,.008)
    for i in 12:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func save(image: Image, label: String) -> void:
    if not output.is_empty(): image.save_png(output.path_join(label + ".png"))

func gain(a: Image, b: Image, rect: Rect2) -> float:
    var total := 0.0
    var count := 0
    for y in range(int(rect.position.y*a.get_height()),int(rect.end.y*a.get_height()),2):
        for x in range(int(rect.position.x*a.get_width()),int(rect.end.x*a.get_width()),2):
            total += b.get_pixel(x,y).get_luminance()-a.get_pixel(x,y).get_luminance()
            count += 1
    return total/maxi(count,1)

func verify() -> bool:
    host.graphics_test_apply({"pipeline":1,"preset":1,"glow":0,"shafts":2},false)
    host.restart_smoke_scene()
    host.set_camera_view_for_test(1)
    var world := host.get_node("Presentation")
    var camera := world.get_node("Camera") as Camera3D
    var sun := world.get_node("Sun") as DirectionalLight3D
    var overlay := camera.get_node_or_null("SunShafts") as MeshInstance3D
    if not overlay: return false
    var material := overlay.mesh.surface_get_material(0) as ShaderMaterial
    probe_material = material
    var cached_mesh := overlay.mesh as PlaneMesh
    if not cached_mesh or not overlay.has_method("configure_rays"): return false
    var rebuilds: int = overlay.get("grid_rebuilds")
    if material.get_shader_parameter("ray_samples") != 64: return false
    var direction := sun.global_basis.z.normalized()
    camera.global_position.y = 220.0
    camera.look_at(camera.global_position+(direction-Vector3.UP*.20).normalized()*100.0)
    # Freeze cloud attenuation for matched captures; isolate shafts from glare/bloom.
    host.classic_graphics_debug({"Procedural clouds":false,"Sun glare":false,"Lens flare":false,"Sun shafts":false})
    # Keep the optical mask comparison independent of the animated panorama and
    # sky radiance updates. Real track atmospheres have a separate solar fixture.
    probe_environment = world.get_node("Environment").environment
    var off := await frame()
    save(off,"rays-off")
    host.classic_graphics_debug({"Sun shafts":true})
    var on := await frame()
    save(on,"rays-on")
    if overlay.mesh != cached_mesh or overlay.get("grid_rebuilds") != rebuilds: return false
    var response := gain(off,on,Rect2(.20,.30,.60,.65))
    print("GOD_RAYS_GAIN ",response)
    if response < .003 or response > .12: return false
    # High-energy saved profiles must not turn translucent airlight into a white
    # foreground overlay. Compare matched frames with glare and bloom disabled.
    var state: Dictionary = host.classic_graphics_debug({})
    host.classic_graphics_debug({"shaft_energy":.3,"sun_intensity":8.0,"Sun shafts":false})
    var stress_off := await frame()
    host.classic_graphics_debug({"Sun shafts":true})
    var stress_on := await frame()
    var clipped := 0
    var samples := 0
    for y in range(0,stress_on.get_height(),3):
        for x in range(0,stress_on.get_width(),3):
            samples += 1
            if stress_on.get_pixel(x,y).get_luminance() > .98 and stress_off.get_pixel(x,y).get_luminance() < .9:
                clipped += 1
    var clipped_fraction := float(clipped)/maxi(samples,1)
    print("GOD_RAYS_NEW_CLIPPING ",clipped_fraction)
    save(stress_on,"rays-high-energy")
    if clipped_fraction > .005: return false
    host.classic_graphics_debug({"shaft_energy":state.shaft_energy,"sun_intensity":state.sun_intensity})
    # Opaque slats should interrupt radial paths, with openings between them.
    var slats := Node3D.new()
    camera.add_child(slats)
    var dark := StandardMaterial3D.new()
    dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    dark.albedo_color = Color(.01,.01,.01)
    for x in [-1.4,-.7,.7,1.4]:
        var mesh := MeshInstance3D.new()
        var box := BoxMesh.new()
        box.size = Vector3(.24,6.0,.1)
        mesh.mesh = box
        mesh.material_override = dark
        slats.add_child(mesh)
        mesh.position = Vector3(x,0,-5)
    var patterned := await frame()
    save(patterned,"rays-slats")
    host.classic_graphics_debug({"Sun shafts":false})
    var patterned_off := await frame()
    save(patterned_off,"rays-slats-off")
    var patterned_gain := gain(patterned_off,patterned,Rect2(.20,.30,.60,.65))
    # Compare the same unobstructed background to the left of the slats. The
    # slats cross its radial path toward the sun, reducing incoming light there.
    var wing := Rect2(.15,.28,.20,.12)
    var clear_wing := gain(off,on,wing)
    var masked_wing := gain(patterned_off,patterned,wing)
    print("GOD_RAYS_SLATS_GAIN ",patterned_gain," clear_wing=",clear_wing," masked_wing=",masked_wing)
    if patterned_gain < .002 or masked_wing >= clear_wing*.98: return false
    host.classic_graphics_debug({"Sun shafts":true})
    # Hiding the disk alone must retain rays from the surrounding open atmosphere.
    var blocker := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(2,2,.3)
    blocker.mesh = box
    blocker.material_override = dark
    world.add_child(blocker)
    blocker.global_position = camera.global_position+direction*12.0
    blocker.look_at(camera.global_position)
    var partial_on := await frame()
    host.classic_graphics_debug({"Sun shafts":false})
    var partial_off := await frame()
    var partial_gain := gain(partial_off,partial_on,Rect2(.20,.30,.60,.65))
    print("GOD_RAYS_RIDGE_GAIN ",partial_gain)
    save(partial_on,"rays-ridge")
    if partial_gain < .0003: return false
    # Full aperture occlusion must still close the effect, including its wider halo.
    box.size = Vector3(12,12,.3)
    host.classic_graphics_debug({"Sun shafts":true})
    var blocked_on := await frame()
    host.classic_graphics_debug({"Sun shafts":false})
    var blocked_off := await frame()
    save(blocked_on,"rays-blocked")
    var leak := absf(gain(blocked_off,blocked_on,Rect2(.20,.30,.60,.65)))
    print("GOD_RAYS_OCCLUSION ",leak)
    if leak > .001: return false
    blocker.free()
    slats.free()
    # A source outside the frame must fade gently rather than wash the viewport.
    camera.look_at(camera.global_position+direction*100.0)
    var half_horizontal := atan(tan(deg_to_rad(camera.fov)*.5)*float(root.size.x)/root.size.y)
    camera.rotate_object_local(Vector3.UP,half_horizontal+.04)
    var offscreen := camera.unproject_position(camera.global_position+direction*100.0)
    if offscreen.x >= 0.0 and offscreen.x <= root.size.x: return false
    host.classic_graphics_debug({"Sun shafts":true})
    var edge_on := await frame()
    host.classic_graphics_debug({"Sun shafts":false})
    var edge_off := await frame()
    var edge_gain := gain(edge_off,edge_on,Rect2(.1,.1,.8,.8))
    print("GOD_RAYS_OFFSCREEN_GAIN ",edge_gain)
    save(edge_on,"rays-offscreen")
    if edge_gain < -.001 or edge_gain > .025: return false
    host.classic_graphics_debug({"Sun shafts":true})
    camera.look_at(camera.global_position-direction*100.0)
    var behind_on := await frame()
    host.classic_graphics_debug({"Sun shafts":false})
    var behind_off := await frame()
    if absf(gain(behind_off,behind_on,Rect2(.1,.1,.8,.8))) > .001: return false
    host.classic_graphics_debug({"Sun shafts":true})
    # Ordinary frames and on/off toggles must reuse native meshes. Only a real
    # viewport size change may rebuild the field at its fixed pixel pitch.
    if overlay.mesh != cached_mesh or overlay.get("grid_rebuilds") != rebuilds: return false
    var previous_size := root.size
    root.size += Vector2i(64,32)
    await frame()
    if overlay.get("field_supported"):
        if overlay.get("grid_rebuilds") != rebuilds+1 or overlay.mesh == cached_mesh: return false
    elif overlay.get("grid_rebuilds") != rebuilds or overlay.mesh != cached_mesh:
        return false
    if overlay.mesh.surface_get_material(0) != material: return false
    root.size = previous_size
    await frame()
    host.graphics_test_apply({"pipeline":0},false)
    return not overlay.visible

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
    print("ROADWARS_GOD_RAYS_OK" if ok else "ROADWARS_GOD_RAYS_FAILED")
    quit(0 if ok else 1)
