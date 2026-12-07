extends SceneTree

var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func centre(viewport: SubViewport) -> Color:
    for i in 8:
        await process_frame
        await RenderingServer.frame_post_draw
    return viewport.get_texture().get_image().get_pixel(128,128)

func probe(source: ShaderMaterial, glass: bool) -> bool:
    var material := source.duplicate() as ShaderMaterial
    material.next_pass=null
    # Isolate roof occlusion from Godot's ambient-luminance specular heuristic.
    var shader := Shader.new()
    var code: String=source.shader.code
    var mode_end := code.find(";",code.find("render_mode"))
    shader.code=code.insert(mode_end,", specular_occlusion_disabled")
    material.shader=shader
    material.set_shader_parameter("vehicle_track_glass",true)
    material.set_shader_parameter("whole_glass",true)
    material.set_shader_parameter("vehicle_directional_specular",1.0)
    material.set_shader_parameter("vehicle_damage_enabled",false)
    material.set_shader_parameter("station_skylight_enabled",false)
    material.set_shader_parameter("cloud_shadow_strength",0.0)
    material.set_shader_parameter("indoor_ambient",Color.BLACK)
    material.set_shader_parameter("original_vertex_override",Vector4(1,1,1,1))
    material.set_shader_parameter("vertex_alpha_override",1.0)
    material.set_shader_parameter("coverage_scale",1.0)
    material.set_shader_parameter("alpha_cutoff",0.0)
    material.set_shader_parameter("finish_tile",Vector2.ZERO)
    material.set_shader_parameter("finish_metal_a",Vector4.ZERO)
    material.set_shader_parameter("finish_metal_b",Vector4.ZERO)
    var pigment := Image.create(4,4,false,Image.FORMAT_RGBA8)
    pigment.fill(Color(.12,.2,.4))
    material.set_shader_parameter("diffuse_map",ImageTexture.create_from_image(pigment))
    var mask := Image.create(4,4,false,Image.FORMAT_RGBA8)
    mask.fill(Color.BLACK)
    material.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(mask))
    var cover := Image.create(4,4,false,Image.FORMAT_RGBAF)
    cover.fill(Color(-2,2,1,0))
    material.set_shader_parameter("cover_map",ImageTexture.create_from_image(cover))
    material.set_shader_parameter("cover_bounds",Vector4(-10,-10,.05,.05))
    var viewport := SubViewport.new()
    viewport.size=Vector2i(256,256)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var camera := Camera3D.new()
    viewport.add_child(camera)
    var plane := MeshInstance3D.new()
    var quad := QuadMesh.new()
    quad.size=Vector2(2,2)
    plane.mesh=quad
    plane.position.z=-3
    plane.material_override=material
    viewport.add_child(plane)
    var environment := WorldEnvironment.new()
    var env := Environment.new()
    env.background_mode=Environment.BG_COLOR
    env.background_color=Color.BLACK
    env.ambient_light_source=Environment.AMBIENT_SOURCE_COLOR
    env.ambient_light_color=Color.BLACK
    # This also scales base sky specular; use black ambient colour to isolate reflections.
    env.ambient_light_energy=1.0
    env.reflected_light_source=Environment.REFLECTION_SOURCE_DISABLED
    environment.environment=env
    viewport.add_child(environment)
    var sun := DirectionalLight3D.new()
    sun.light_energy=.3
    viewport.add_child(sun)
    material.set_shader_parameter("has_cover",false)
    var outside := await centre(viewport)
    material.set_shader_parameter("has_cover",true)
    var sheltered := await centre(viewport)
    var opening := Image.create(2,2,false,Image.FORMAT_RGBAF)
    opening.fill(Color(1,1,1,1))
    material.set_shader_parameter("station_skylight_enabled",true)
    material.set_shader_parameter("station_skylight_map",ImageTexture.create_from_image(opening))
    material.set_shader_parameter("station_skylight_bounds",Vector4(-5,-5,10,10))
    material.set_shader_parameter("station_skylight_sun",Vector3.UP)
    material.set_shader_parameter("station_skylight_top",1.0)
    var skylight := await centre(viewport)
    material.set_shader_parameter("station_skylight_enabled",false)
    sun.light_energy=0.0
    var sky_shader := Shader.new()
    sky_shader.code="shader_type sky; void sky() { COLOR=vec3(1.0); }"
    var sky_material := ShaderMaterial.new()
    sky_material.shader=sky_shader
    var sky := Sky.new()
    sky.sky_material=sky_material
    sky.radiance_size=Sky.RADIANCE_SIZE_256
    sky.process_mode=Sky.PROCESS_MODE_REALTIME
    env.sky=sky
    env.background_mode=Environment.BG_SKY
    env.reflected_light_source=Environment.REFLECTION_SOURCE_SKY
    env.background_energy_multiplier=2.0
    material.set_shader_parameter("has_cover",false)
    var sky_open := await centre(viewport)
    material.set_shader_parameter("has_cover",true)
    var sky_blocked := await centre(viewport)
    var paint_edge_ok := true
    if not glass:
        # Blue enamel must keep its colour under a white sky at a grazing angle.
        material.set_shader_parameter("has_cover",false)
        plane.rotation.y=deg_to_rad(75.0)
        env.ambient_light_color=Color.WHITE
        env.ambient_light_energy=.5
        var edge := await centre(viewport)
        print("VEHICLE_PAINT_EDGE colour=",edge)
        paint_edge_ok=edge.b>edge.r*1.4 and edge.b>edge.g*1.15
        plane.rotation.y=0.0
        env.ambient_light_color=Color.BLACK
        env.ambient_light_energy=1.0
        material.set_shader_parameter("has_cover",true)
    env.reflected_light_source=Environment.REFLECTION_SOURCE_DISABLED
    env.background_mode=Environment.BG_COLOR
    var lamp := OmniLight3D.new()
    lamp.position.z=-1
    lamp.omni_range=5.0
    lamp.light_energy=.5
    viewport.add_child(lamp)
    var local_inside := await centre(viewport)
    material.set_shader_parameter("has_cover",false)
    var local_outside := await centre(viewport)
    print("VEHICLE_SHELTER glass=",glass," sun=",outside," roof=",sheltered,
        " skylight=",skylight," sky=",sky_open," blocked_sky=",sky_blocked,
        " local_inside=",local_inside," local_outside=",local_outside)
    viewport.get_texture().get_image().save_png(output.path_join("glass-local.png" if glass else "paint-local.png"))
    viewport.free()
    return check(paint_edge_ok and outside.get_luminance()>.1 and sheltered.get_luminance()<outside.get_luminance()*.1+.002
        and skylight.get_luminance()>outside.get_luminance()*.8
        and sky_open.get_luminance()>.02 and sky_blocked.get_luminance()<sky_open.get_luminance()*.15+.002
        and local_inside.get_luminance()>.03 and local_inside.get_luminance()>local_outside.get_luminance()*.8,
        "Paint edge colour, sun/sky shelter, real skylight or local-light reflection regression")

func run() -> void:
    root.unfocusable=true
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-output="): output=argument.trim_prefix("--capture-output=")
    var host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    for i in 4: host.competition_test_step(1.0/60.0,true)
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    var body: ShaderMaterial
    var glazing: ShaderMaterial
    for node in host.find_children("*","MeshInstance3D",true,false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        var candidate := node.get_active_material(0) as ShaderMaterial
        if not candidate or "vec4 masks = vehicle_body_finish(UV);" not in candidate.shader.code: continue
        var glass := candidate.next_pass as ShaderMaterial
        if not glass or "vehicle_track_glass" not in glass.shader.code: continue
        if not check("shadows_disabled" not in glass.shader.code,"Glass disabled native shadow reception"): return
        if not check(glass.get_shader_parameter("vehicle_track_glass")
                and glass.get_shader_parameter("has_cover")==candidate.get_shader_parameter("has_cover")
                and glass.get_shader_parameter("cover_map")==candidate.get_shader_parameter("cover_map")
                and glass.get_shader_parameter("cover_bounds")==candidate.get_shader_parameter("cover_bounds"),
                "Live glass did not receive body shelter bindings"): return
        if not check(glass.get_shader_parameter("has_cover"),"Track has no prepared shelter map"): return
        body=candidate
        glazing=glass
        break
    if not check(body!=null and glazing!=null,"Sheltered vehicle materials missing"): return
    if not await probe(body,false) or not await probe(glazing,true): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Shelter test retained native resources"): return
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    print("ROADWARS_VEHICLE_SHELTER_OK")
    quit()
