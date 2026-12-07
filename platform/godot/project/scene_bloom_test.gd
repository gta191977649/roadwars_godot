extends SceneTree

var host
var output := ""

func _initialize() -> void:
    call_deferred("run")

# The fixed preview cameras frame the workshop aperture and the podium roof.
func daylight_contrast(image: Image, garage: bool) -> bool:
    var opening := Rect2(.41,.004,.09,.02) if garage else Rect2(.16,.01,.66,.28)
    var wall := Rect2(.64,.07,.12,.05) if garage else Rect2(.80,.31,.08,.29)
    var means: Array[float] = []
    for rect in [opening, wall]:
        var total := 0.0
        var clipped := 0
        var count := 0
        for y in range(int(rect.position.y*image.get_height()), int(rect.end.y*image.get_height()), 2):
            for x in range(int(rect.position.x*image.get_width()), int(rect.end.x*image.get_width()), 2):
                var luma := image.get_pixel(x,y).get_luminance()
                total += luma
                if luma > .95: clipped += 1
                count += 1
        if count == 0 or clipped > .06*count: return false
        means.append(total/count)
    return means[0] > means[1]*2.8 and means[0] > (.60 if garage else .30)

func test_scene(label: String) -> bool:
    var environment: Environment = host.find_child("Environment", true, false).environment
    # Let native materials and GPU particles settle before taking matched frames.
    for i in 45:
        await process_frame
        await RenderingServer.frame_post_draw
    var medium := 0.0
    var baseline: Image
    for quality in [0, 1, 2]:
        if not host.graphics_test_apply({"glow":quality}, false):
            return false
        if environment.glow_enabled != (quality > 0):
            return false
        if quality == 1:
            medium = environment.glow_intensity
        if quality == 2 and (environment.glow_intensity <= medium or environment.glow_bloom != 0):
            return false
        for i in 4:
            await process_frame
            await RenderingServer.frame_post_draw
        var check_daylight := label in ["Garage", "victory", "defeat"]
        if check_daylight or not output.is_empty() or label == "Venom Beach":
            var image := root.get_texture().get_image()
            if quality == 0: baseline = image
            if quality == 2 and label == "Venom Beach":
                var delta := 0.0
                var count := 0
                for y in range(0,image.get_height(),4):
                    for x in range(0,image.get_width(),4):
                        delta += image.get_pixel(x,y).get_luminance()-baseline.get_pixel(x,y).get_luminance()
                        count += 1
                delta /= count
                print("BLOOM_REAL_SCENE_GAIN ",delta)
                if delta < .004:
                    push_error("Race bloom has no visible image response")
                    return false
            if check_daylight and not daylight_contrast(image, label == "Garage"):
                push_error("Exterior/interior luminance or highlight clipping: " + label)
                return false
            if output.is_empty(): continue
            if image.save_png(output.path_join("%s-%d.png" % [label, quality])) != OK:
                return false
    print("SCENE_BLOOM ", label, " threshold=", environment.glow_hdr_threshold,
        " intensity=", medium, " broad=", environment.get_glow_level(4))
    return host.graphics_test_apply({"glow":0}, false) and not environment.glow_enabled

# Exercise the threshold even when a start grid has no bright fixture in view.
func probe_halo() -> bool:
    var viewport := SubViewport.new()
    viewport.size = Vector2i(400, 240)
    viewport.own_world_3d = true
    viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var camera := Camera3D.new()
    viewport.add_child(camera)
    camera.environment = host.find_child("Environment", true, false).environment
    var source: MeshInstance3D
    for bright in [false, true]:
        var patch := MeshInstance3D.new()
        var quad := QuadMesh.new()
        quad.size = Vector2.ONE * (.12 if bright else .8)
        var shader := Shader.new()
        var radiance := "vec3(8.,3.,.5)" if bright else "vec3(.008)"
        shader.code = "shader_type spatial; render_mode unshaded, fog_disabled; void fragment(){ALBEDO=" + radiance + ";}"
        var material := ShaderMaterial.new()
        material.shader = shader
        quad.material = material
        patch.mesh = quad
        patch.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        camera.add_child(patch)
        patch.position = Vector3(0,0,-1 if bright else -1.2)
        if bright: source = patch
    var edge := camera.unproject_position(source.to_global(Vector3(.06,0,0)))
    var samples: Array[Color] = []
    for quality in [0, 2]:
        host.graphics_test_apply({"glow":quality}, false)
        for i in 5:
            await process_frame
            await RenderingServer.frame_post_draw
        var image := viewport.get_texture().get_image()
        var sum := Color(0,0,0,0)
        for x in range(2,6):
            for y in range(-3,4):
                sum += image.get_pixelv(Vector2i(edge) + Vector2i(x,y))
        samples.append(sum / 28.0)
    viewport.free()
    var halo := samples[1] - samples[0]
    print("BLOOM_PROBE outside HDR patch ", halo)
    return halo.r > .01 and halo.r > halo.b

func run() -> void:
    var track := ""
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--race-track="): track = arg.trim_prefix("--race-track=")
        if arg.begins_with("--capture-output="): output = arg.trim_prefix("--capture-output=")
    if not output.is_empty(): DirAccess.make_dir_recursive_absolute(output)
    root.unfocusable = true
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok: bool = host.graphics_test_apply({"pipeline":1, "preset":1}, false)
    if not track.is_empty():
        host.restart_smoke_scene()
        host.set_camera_view_for_test(1)
        for i in 6: host.competition_test_step(1.0/60.0, true)
        ok = ok and await test_scene(track)
        ok = ok and await probe_halo()
        host.graphics_test_apply({"glow":2, "pipeline":0}, false)
        ok = ok and not host.find_child("Environment", true, false).environment.glow_enabled
    else:
        for page in ["", "tires", "drive_train", "weapons", "armor", "repair", "paint"]:
            ok = ok and host.preview_frontend_screen("modify_vehicle", 3.0, page)
            ok = ok and await test_scene("Garage" if page.is_empty() else page)
        for page in ["victory", "defeat"]:
            ok = ok and host.preview_frontend_screen(page, 3.0, "")
            ok = ok and await test_scene(page)
        host.graphics_test_apply({"glow":2}, false)
        ok = ok and host.preview_frontend_screen("main_menu", 1.0, "")
        ok = ok and not host.find_child("Environment", true, false).environment.glow_enabled
    root.remove_child(host)
    if host.get_live_rids() != 0:
        push_error("Bloom fixture retained presentation resources after tree exit")
        ok = false
    host.free()
    host = null
    # Native resource destruction is queued to the render thread. Complete real
    # frames before renderer shutdown so deferred texture frees are observable.
    for frame in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    print("ROADWARS_SCENE_BLOOM_OK" if ok else "ROADWARS_SCENE_BLOOM_FAILED")
    quit(0 if ok else 1)
