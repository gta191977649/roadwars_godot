extends SceneTree

var host: Node
var failed := false

func _initialize() -> void:
    call_deferred("run_test")

func require(ok: bool, message: String) -> bool:
    if not ok:
        failed = true
        push_error(message)
    return ok

func frames(count: int = 4) -> void:
    for i in count: await process_frame

func picture() -> Image:
    await frames(24)
    await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func optical_state() -> Dictionary:
    var environment: Environment = host.get_node("Presentation/Environment").environment
    var camera: Camera3D = host.get_node("Presentation/Camera")
    var material: ShaderMaterial = environment.sky.sky_material
    var shafts: ShaderMaterial = camera.get_node("SunShafts").mesh.surface_get_material(0)
    return {"fov":camera.fov, "texture_filtering":root.anisotropic_filtering_level,
        "radius":material.get_shader_parameter("solar_radius"),
        "halo":material.get_shader_parameter("solar_halo"),
        "disk_energy":material.get_shader_parameter("disk_energy"),
        "sky_shader":material.shader.code, "solar_shader":shafts.shader.code,
        "shaft_radius":shafts.get_shader_parameter("solar_radius"),
        "shaft_energy":shafts.get_shader_parameter("intensity"),
        "ray_samples":shafts.get_shader_parameter("ray_samples"),
        "bloom_enabled":environment.glow_enabled, "bloom_intensity":environment.glow_intensity}

func solar_bounds(image: Image) -> Dictionary:
    var centre := image.get_size()/2
    var low := Vector2i(100000,100000)
    var high := Vector2i(-1,-1)
    var area := 0
    for y in range(centre.y-64, centre.y+64):
        for x in range(centre.x-64, centre.x+64):
            if image.get_pixel(x,y).get_luminance() > .95:
                area += 1
                low = low.min(Vector2i(x,y))
                high = high.max(Vector2i(x,y))
    return {"area":area,"size":high-low+Vector2i.ONE,"low":low}

func input_mouse(position: Vector2, down: bool) -> void:
    var motion := InputEventMouseMotion.new()
    motion.position = position
    Input.parse_input_event(motion)
    var button := InputEventMouseButton.new()
    button.position = position
    button.button_index = MOUSE_BUTTON_LEFT
    button.pressed = down
    Input.parse_input_event(button)

func click_ui(key: String, offset := 0.0) -> void:
    host.notification(Node.NOTIFICATION_APPLICATION_FOCUS_IN)
    var positions: Dictionary = host.get_track_viewer_state().ui_positions
    if not require(positions.has(key), "Missing graphics widget: " + key): return
    var p := Vector2(positions[key][0]+offset,positions[key][1])
    var motion := InputEventMouseMotion.new()
    motion.position = p
    Input.parse_input_event(motion)
    await frames(2)
    input_mouse(p,true)
    await frames(2)
    input_mouse(p,false)
    await frames(3)

func action(values: Dictionary) -> bool:
    return require(host.track_viewer_action(values), "Action failed: "+str(values.get("op"))+
        " / "+str(host.get_track_viewer_state().get("status")))

func run_test() -> void:
    root.size = Vector2i(1280,720)
    root.unfocusable = true
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    await frames(10)
    host.set_process(false)
    var original_filter := root.anisotropic_filtering_level
    var original_fov: float = host.get_node("Presentation/Camera").fov
    require(host.enter_track_viewer(), "Cannot enter Original viewer")
    action({"op":"restore","document":host.get_track_viewer_state()})
    require(root.anisotropic_filtering_level == original_filter, "Original filtering changed on entry")
    require(is_equal_approx(host.get_track_viewer_state().fov,original_fov), "Original FOV changed on entry")
    host.set_process(true)
    action({"op":"exit"})
    await frames(4)
    host.queue_free()
    await frames(4)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    await frames(10)
    host.set_process(false)
    require(host.graphics_test_apply({"pipeline":0,"preset":2},false), "Cannot select race quality")
    host.restart_smoke_scene()
    host.present_test_frame()
    host.classic_graphics_debug({"enhanced":true,"Bloom":true})
    require(host.get_graphics_state().pipeline == 1, "Race diagnostics bypassed shared pipeline settings")
    if DisplayServer.get_name() != "headless":
        require(host.get_node("Presentation/Environment").environment.glow_enabled,
            "Race diagnostic Enhanced toggle did not activate bloom")
    host.classic_graphics_debug({"enhanced":true,"solar_radius":.026,"solar_halo":0.,
        "sun_pitch":-60.,"sun_yaw":15.,"sun_intensity":1.,"Bloom":false,
        "HDR tone mapping":false,"Colour grading":false,"Atmospheric scattering":false,
        "Procedural clouds":false,"Cloud shadows":false,"Sun glare":false,"Sun shafts":false,
        "shaft_energy":.08,"bloom_intensity":.23})
    var camera: Camera3D = host.get_node("Presentation/Camera")
    var sun: DirectionalLight3D = host.get_node("Presentation/Sun")
    camera.fov = 67.
    camera.look_at(camera.global_position+sun.global_basis.z*100.)
    var source_pose := camera.global_transform
    var source_fov := camera.fov
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    var race_optics: Dictionary = {}
    var race_image: Image
    if DisplayServer.get_name() != "headless":
        race_image = await picture()
        race_optics = optical_state()
        race_image.save_png("res://race_sun.png")
    require(host.enter_track_viewer(), "Cannot enter viewer")
    var baseline: Dictionary = host.get_track_viewer_state()
    require(is_equal_approx(baseline.fov,source_fov), "Viewer did not inherit actual race FOV")
    require(is_equal_approx(baseline.profile.solar_radius,.026), "Viewer lost live race sun radius")
    require(is_equal_approx(baseline.profile.shaft_energy,.08), "Viewer lost live race shaft settings")
    require(is_equal_approx(baseline.profile.bloom_intensity,.23), "Viewer lost live race bloom settings")
    require(baseline.enhanced, "Viewer lost active race pipeline")
    var forward := -source_pose.basis.z
    var radians := .017455555498600006
    var shot: Dictionary = baseline.duplicate(true)
    shot.eye = [source_pose.origin.x,source_pose.origin.y,-source_pose.origin.z]
    shot.yaw = atan2(forward.x,-forward.z)/radians
    shot.pitch = asin(forward.y)/radians
    action({"op":"restore","document":shot})
    if DisplayServer.get_name() != "headless":
        var viewer_image := await picture()
        var viewer_optics := optical_state()
        viewer_image.save_png("res://viewer_sun.png")
        for field in ["radius","halo","disk_energy","sky_shader","solar_shader","shaft_radius","texture_filtering"]:
            require(viewer_optics[field] == race_optics[field], "Race/viewer rendering differs: "+field)
        require(is_equal_approx(viewer_optics.fov,race_optics.fov), "Native FOV differs")
        var a := solar_bounds(race_image)
        var b := solar_bounds(viewer_image)
        print("TRACKVIEW_SOLAR_PARITY race=",a," viewer=",b," fov=",source_fov)
        require(a.area > 100 and a.area < 8000, "Solar probe did not frame the source disc")
        require(abs(a.area-b.area) <= maxi(12,int(a.area*.03)), "Solar disc pixel area changed")
        require(abs(a.size.x-b.size.x)<=1 and abs(a.size.y-b.size.y)<=1, "Solar disc dimensions changed")
    host.set_process(true)
    for layer in host.find_children("*","CanvasLayer",true,false): layer.show()
    host.notification(Node.NOTIFICATION_APPLICATION_FOCUS_IN)
    await frames(5)
    await click_ui("inspector_render")
    await frames(3)
    var before: Dictionary = host.get_track_viewer_state()
    if not require(before.ui_positions.has("solar_radius"), "Render effects category did not expose sun size"):
        host.queue_free()
        await frames(8)
        await create_timer(.2).timeout
        quit(1)
        return
    await click_ui("solar_radius",70.)
    var edited: Dictionary = host.get_track_viewer_state()
    require(edited.profile.solar_radius > before.profile.solar_radius, "Sun size slider did not update")
    if DisplayServer.get_name() != "headless":
        await RenderingServer.frame_post_draw
        root.get_texture().get_image().save_png("res://graphics_sun.png")
    await click_ui("sun_section")
    await click_ui("bloom_section")
    await click_ui("Bloom")
    await click_ui("bloom_intensity",40.)
    if DisplayServer.get_name() != "headless":
        await RenderingServer.frame_post_draw
        root.get_texture().get_image().save_png("res://graphics_bloom.png")
    host.classic_graphics_debug({"Atmospheric scattering":true,"Sun shafts":true})
    await click_ui("bloom_section")
    await click_ui("shaft_section")
    await click_ui("shaft_energy",60.)
    var effects: Dictionary = host.get_track_viewer_state()
    if DisplayServer.get_name() != "headless":
        var optics := optical_state()
        require(is_equal_approx(optics.radius,effects.profile.solar_radius), "Sun size did not reach sky shader")
        require(is_equal_approx(optics.shaft_radius,effects.profile.solar_radius), "Sun size did not reach optical shader")
        require(is_equal_approx(optics.shaft_energy,effects.profile.shaft_energy), "Shaft slider did not reach shader")
        require(optics.bloom_enabled and optics.bloom_intensity > 0, "Bloom control did not enable native glow")
        require(is_equal_approx(optics.bloom_intensity,effects.profile.bloom_intensity*2.2*1.4), "Bloom intensity did not reach environment")
        var low_quality := effects.duplicate(true)
        low_quality.quality.shafts = 0
        action({"op":"restore","document":low_quality})
        require(optical_state().ray_samples == 40, "Live quality did not update shaft sample budget")
        action({"op":"restore","document":effects})
        require(optical_state().ray_samples == 64, "Cinematic quality did not restore shaft sample budget")
        await RenderingServer.frame_post_draw
        root.get_texture().get_image().save_png("res://graphics_panel.png")
    action({"op":"save","name":"Effects"})
    var saved: Dictionary = host.get_track_viewer_state()
    var changed := saved.duplicate(true)
    changed.profile.solar_radius = .008
    changed.profile.sun_disc = false
    changed.profile.bloom_intensity = .01
    changed.profile.shaft_energy = .001
    action({"op":"restore","document":changed})
    action({"op":"load","name":"Effects"})
    require(host.get_track_viewer_state().profile == saved.profile, "Effect settings did not round-trip")
    var pose_before_reset: Array = host.get_track_viewer_state().eye
    action({"op":"reset_graphics"})
    var reset: Dictionary = host.get_track_viewer_state()
    require(reset.profile == baseline.profile, "Reset did not restore the inherited race baseline")
    require(reset.eye == pose_before_reset and reset.vehicles == saved.vehicles, "Reset changed composition")
    action({"op":"exit"})
    await frames(5)
    host.queue_free()
    await frames(8)
    await create_timer(.2).timeout
    if not failed: print("ROADWARS_TRACKVIEWER_RENDER_OK")
    quit(1 if failed else 0)
