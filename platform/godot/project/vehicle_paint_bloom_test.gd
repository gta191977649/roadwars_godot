extends SceneTree

var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func probe(source: ShaderMaterial, environment: Environment) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(400,240)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    viewport.add_child(Camera3D.new())
    var world := WorldEnvironment.new()
    var env := environment.duplicate() as Environment
    env.background_mode=Environment.BG_COLOR
    env.background_color=Color(.005,.005,.005)
    env.ambient_light_source=Environment.AMBIENT_SOURCE_COLOR
    env.ambient_light_color=Color.BLACK
    env.ambient_light_energy=0
    env.reflected_light_source=Environment.REFLECTION_SOURCE_DISABLED
    env.fog_enabled=false
    env.volumetric_fog_enabled=false
    world.environment=env
    viewport.add_child(world)
    var material := source.duplicate() as ShaderMaterial
    material.next_pass=null
    material.set_shader_parameter("has_cover",false)
    material.set_shader_parameter("station_skylight_enabled",false)
    material.set_shader_parameter("cloud_shadow_strength",0.0)
    material.set_shader_parameter("vehicle_structure_enabled",false)
    material.set_shader_parameter("vehicle_damage_enabled",false)
    material.set_shader_parameter("original_vertex_override",Vector4(1,1,1,1))
    material.set_shader_parameter("tint",Color.WHITE)
    material.set_shader_parameter("finish_metal_a",Vector4.ZERO)
    material.set_shader_parameter("finish_metal_b",Vector4.ZERO)
    var mask := Image.create(2,2,false,Image.FORMAT_RGB8)
    mask.fill(Color.BLACK)
    material.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(mask))
    var pigment := Image.create(2,2,false,Image.FORMAT_RGBA8)
    pigment.fill(Color(.02,.08,.42))
    material.set_shader_parameter("diffuse_map",ImageTexture.create_from_image(pigment))
    var plane := MeshInstance3D.new()
    plane.mesh=QuadMesh.new()
    plane.mesh.size=Vector2(2,1.2)
    plane.position.z=-3
    plane.material_override=material
    viewport.add_child(plane)
    var lamp := OmniLight3D.new()
    lamp.position.z=-1
    lamp.omni_range=8
    # A bright fixture must exceed even the conservative station HDR threshold.
    lamp.light_energy=1.8
    viewport.add_child(lamp)
    var images := []
    for enabled in [false,true]:
        env.glow_enabled=enabled
        for i in 8:
            await process_frame
            await RenderingServer.frame_post_draw
        var capture := viewport.get_texture().get_image()
        images.append(capture)
        capture.save_png(output.path_join("paint-bloom-on.png" if enabled else "paint-bloom-off.png"))
    var halo := 0
    var peak := 0.0
    var gain := 0.0
    for y in 240:
        for x in 400:
            var before: Color=images[0].get_pixel(x,y)
            var after: Color=images[1].get_pixel(x,y)
            peak=max(peak,before.r)
            if before.r<.7 and after.r-before.r>.003:
                halo+=1
                gain=max(gain,after.r-before.r)
    var method := RenderingServer.get_current_rendering_method()
    print("PAINT_BLOOM method=",method," peak=",peak," halo pixels=",halo," halo gain=",gain,
        " highlight=",source.get_shader_parameter("vehicle_paint_highlight_gain"),
        " coat roughness=",source.get_shader_parameter("vehicle_paint_coat_roughness"),
        " threshold=",env.glow_hdr_threshold," intensity=",env.glow_intensity)
    viewport.free()
    return check(peak>.7 and (method!="forward_plus" or halo>12),
        "Real-light paint highlight or its soft Bloom halo is missing")

func run() -> void:
    var race := "--race" in OS.get_cmdline_user_args()
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): output=arg.trim_prefix("--capture-output=")
    var host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1,"glow":1},false)
    if race:
        for i in 4: host.competition_test_step(1.0/60.0,true)
    else:
        if not check(host.preview_frontend_screen("modify_vehicle",3.0,""),"Garage unavailable"): return
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    var paint: ShaderMaterial
    for node in host.find_children("*","MeshInstance3D",true,false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        var candidate := node.get_active_material(0) as ShaderMaterial
        if candidate and "vec4 masks = vehicle_body_finish(UV);" in candidate.shader.code:
            paint=candidate
            break
    if not check(paint!=null,"Real vehicle paint material unavailable"): return
    var environment: Environment=host.find_child("Environment",true,false).environment
    root.get_texture().get_image().save_png(output.path_join("scene-paint.png"))
    if not await probe(paint,environment): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Paint Bloom test retained native resources"): return
    host.free()
    var until := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<until: await process_frame
    print("ROADWARS_PAINT_BLOOM_OK")
    quit()
