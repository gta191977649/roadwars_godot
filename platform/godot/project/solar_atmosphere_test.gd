extends SceneTree

const DIFFUSE_SKIES := ["City Assault", "Coliseum", "Underground"]
var host: Node
var track := "Venom Beach"
var output := ""

func _initialize() -> void:
    call_deferred("run")

func require_ok(ok: bool, message: String) -> bool:
    if not ok:
        push_error(message + " on " + track)
    return ok

func frame() -> Image:
    for i in 10:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func save(image: Image, name: String) -> bool:
    return output.is_empty() or image.save_png(output.path_join(name + ".png")) == OK

func sample(image: Image, uv: Vector2) -> float:
    var sum := 0.0
    var pixel := Vector2i(uv*Vector2(image.get_size()))
    for y in range(-2, 3):
        for x in range(-2, 3):
            sum += image.get_pixelv((pixel+Vector2i(x,y)).clamp(Vector2i.ZERO,image.get_size()-Vector2i.ONE)).get_luminance()
    return sum/25.0

func verify() -> bool:
    if not host.graphics_test_apply({"pipeline":1,"preset":1,"vsync":false},false):
        return false
    host.restart_smoke_scene()
    host.set_camera_view_for_test(1)
    for i in 30:
        if not host.competition_test_step(.1,true):
            return false
    var world := host.get_node("Presentation")
    var camera := world.get_node("Camera") as Camera3D
    var sun := world.get_node("Sun") as DirectionalLight3D
    var overlay := camera.get_node_or_null("SunShafts") as MeshInstance3D
    var diffuse := track in DIFFUSE_SKIES
    if not require_ok((overlay == null) == diffuse, "Incorrect visible-sun coverage"):
        return false
    var state: Dictionary = host.classic_graphics_debug({})
    var driving_pose := camera.global_transform
    if not save(await frame(), "driving"):
        return false
    var direction := sun.global_basis.z.normalized()
    camera.global_position += Vector3.UP*4.0
    camera.look_at(camera.global_position+(direction-Vector3.UP*.24).normalized()*100.0)
    var clear := await frame()
    if not save(clear,"sun-facing"):
        return false
    if not diffuse:
        # Capture the real ground-level view above, then put the optical probe above
        # canyon walls/buildings. An already occluded sun must not produce glare.
        camera.global_position.y = maxf(camera.global_position.y,180.0)
        camera.look_at(camera.global_position+(direction-Vector3.UP*.24).normalized()*100.0)
        var material := overlay.mesh.surface_get_material(0) as ShaderMaterial
        if not require_ok((overlay.layers & 1) == 0 and (overlay.layers & 2) != 0, "Solar camera glare entered reflection layers"):
            return false
        if not require_ok(overlay.visible and material.get_shader_parameter("glare") == state.glare_energy and
                material.get_shader_parameter("glare_radius") == state.glare_radius and
                material.get_shader_parameter("sun_energy") == state.sun_intensity,
                "Solar profile did not reach shader"):
            return false
        var light_uv := camera.unproject_position(camera.global_position+direction*100.0)/root.get_visible_rect().size
        host.classic_graphics_debug({"Sun glare":false,"Sun shafts":false,"Lens flare":false})
        var off := await frame()
        if not save(off,"glare-off"):
            return false
        host.classic_graphics_debug({"Sun glare":true,"Sun shafts":state["Sun shafts"]})
        var on := await frame()
        if not save(on,"glare-on"):
            return false
        var aperture: float = material.get_shader_parameter("sun_aperture")
        var gain := 0.0
        for offset in [Vector2(.12,0),Vector2(.20,.08),Vector2(-.12,.06),Vector2(0,.20)]:
            gain = maxf(gain,sample(on,light_uv+offset)-sample(off,light_uv+offset))
        print("SOLAR_RESPONSE ",track," aperture=",aperture," halo_gain=",gain)
        if aperture > .1 and not require_ok(gain > .001, "Missing broad sunlight glare"):
            return false
        var blocker := MeshInstance3D.new()
        var box := BoxMesh.new()
        box.size = Vector3(2.0,2.0,.4)
        blocker.mesh = box
        var dark := StandardMaterial3D.new()
        dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
        dark.albedo_color = Color(.01,.01,.01)
        blocker.material_override = dark
        world.add_child(blocker)
        blocker.global_position = camera.global_position+direction*12.0
        blocker.look_at(camera.global_position)
        # Bloom intentionally spreads surrounding HDR sky over silhouette edges.
        # Isolate source occlusion from that lens blur instead of treating it as
        # light leaking through geometry. Bloom has its own image-response test.
        host.classic_graphics_debug({"Bloom":false})
        var blocked := await frame()
        if not save(blocked,"occluded"):
            return false
        if not require_ok(sample(blocked,light_uv) < .12, "Solar glare leaked through opaque geometry"):
            return false
        blocker.free()
        host.classic_graphics_debug({"Bloom":state["Bloom"]})
        host.classic_graphics_debug({"Directional sunlight":false})
        if not require_ok(not overlay.visible, "Disabled sunlight retained its glare"):
            return false
        host.classic_graphics_debug({"Directional sunlight":true})
        var viewport := root.get_viewport_rid()
        RenderingServer.viewport_set_measure_render_time(viewport,true)
        var samples: Array[float] = []
        for i in 40:
            await process_frame
            await RenderingServer.frame_post_draw
            if i >= 8:
                samples.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
        samples.sort()
        print("SOLAR_GPU ",track," median_ms=",samples[samples.size()/2])
    camera.global_transform = driving_pose
    host.classic_graphics_debug({"enhanced":false,"view":1})
    if not require_ok(overlay == null or not overlay.visible, "Original view retained solar overlay"):
        return false
    host.classic_graphics_debug({"enhanced":true,"view":0})
    return true

func run() -> void:
    root.unfocusable = true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--race-track="):
            track = arg.trim_prefix("--race-track=")
        if arg.begins_with("--capture-output="):
            output = arg.trim_prefix("--capture-output=")
    if not output.is_empty():
        DirAccess.make_dir_recursive_absolute(output)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await verify()
    root.remove_child(host)
    ok = require_ok(host.get_live_rids() == 0,"Solar fixture leaked host RIDs") and ok
    host.free()
    # Let asynchronous audio/resource retirement drain in wall-clock time even
    # when fixed-FPS rendering advances engine frames faster than real time.
    var deadline := Time.get_ticks_msec()+300
    while Time.get_ticks_msec()<deadline: await process_frame
    if ok:
        print("ROADWARS_SOLAR_ATMOSPHERE_OK ",track)
    quit(0 if ok else 1)
