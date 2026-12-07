extends SceneTree

var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func frame(viewport: Viewport) -> Image:
    for i in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    return viewport.get_texture().get_image()

func sample(image: Image, camera: Camera3D, uv: Vector2) -> Color:
    var point := camera.unproject_position(Vector3((uv.x-.5)*2,(.5-uv.y)*2,-3))
    var value := image.get_pixel(int(point.x),int(point.y))
    # Compatibility writes these diagnostic numeric channels directly to the target.
    return value if RenderingServer.get_current_rendering_method()=="gl_compatibility" else value.srgb_to_linear()

func probe(source: ShaderMaterial) -> bool:
    # Execute the production material calculation; expose its three finish outputs as RGB.
    var code: String=source.shader.code
    var lighting := code.find("\nvoid light()")
    if lighting>=0: code=code.left(lighting)
    var end := code.rfind("\n}")
    code=code.insert(end,"\n    ALBEDO=vec3(METALLIC,ROUGHNESS,CLEARCOAT);\n    EMISSION=vec3(0.0);\n")
    var start := code.find("render_mode")
    var stop := code.find(";",start)
    code=code.left(start)+"render_mode unshaded, cull_disabled, fog_disabled;"+code.substr(stop+1)
    var shader := Shader.new()
    shader.code=code
    var material := source.duplicate() as ShaderMaterial
    material.shader=shader
    material.next_pass=null
    material.set_shader_parameter("vehicle_damage_enabled",true)
    material.set_shader_parameter("original_vertex_override",Vector4(1,1,1,1))
    material.set_shader_parameter("finish_tile",Vector2.ZERO)
    material.set_shader_parameter("finish_metal_a",Vector4.ZERO)
    material.set_shader_parameter("finish_metal_b",Vector4.ZERO)
    var mask := Image.create(4,4,false,Image.FORMAT_RGBA8)
    mask.fill(Color.BLACK)
    material.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(mask))
    var original := Image.create(16,16,false,Image.FORMAT_RGBA8)
    original.fill(Color(.12,.25,.8))
    original.fill_rect(Rect2i(0,0,4,16),Color.WHITE)
    var damaged := original.duplicate() as Image
    damaged.fill_rect(Rect2i(8,8,8,8),Color(.65,.65,.65))
    damaged.fill_rect(Rect2i(8,0,8,8),Color(.02,.02,.02))
    var original_texture := ImageTexture.create_from_image(original)
    var current_texture := ImageTexture.create_from_image(damaged)
    material.set_shader_parameter("vehicle_undamaged_paint",original_texture)
    material.set_shader_parameter("diffuse_map",current_texture)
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
    var result := await frame(viewport)
    var bare := sample(result,camera,Vector2(.75,.75))
    var soot := sample(result,camera,Vector2(.75,.25))
    var stripe := sample(result,camera,Vector2(.125,.5))
    var paint := sample(result,camera,Vector2(.375,.5))
    result.save_png(output.path_join("finish-metal-roughness-clearcoat.png"))
    current_texture.update(original)
    var restored := await frame(viewport)
    var repaired := sample(restored,camera,Vector2(.75,.75))
    print("DAMAGE_FINISH metal/roughness/coat bare=",bare," soot=",soot,
        " stripe=",stripe," paint=",paint," repaired=",repaired)
    viewport.free()
    return check(bare.r>.75 and bare.g>.4 and bare.b<.02
        and soot.r<.03 and soot.g>.7 and soot.b<.02
        and stripe.r<.02 and stripe.b>.65 and paint.r<.02 and paint.b>.65
        and repaired.r<.02 and repaired.b>.65,
        "Damage metal, soot, white-stripe or repair material classification failed")

func run() -> void:
    root.unfocusable=true
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-output="): output=argument.trim_prefix("--capture-output=")
    var host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not check(host.graphics_test_apply({"pipeline":1,"preset":1},false),"Enhanced unavailable"): return
    for i in 4: host.competition_test_step(1.0/60.0,true)
    await frame(root)
    var material: ShaderMaterial
    for node in host.find_children("*","MeshInstance3D",true,false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        var candidate := node.get_active_material(0) as ShaderMaterial
        if candidate and "vec2 damage_finish = vehicle_damage_finish" in candidate.shader.code:
            if not candidate.get_shader_parameter("vehicle_damage_enabled"): continue
            var original := candidate.get_shader_parameter("vehicle_undamaged_paint") as Texture2D
            if not check(original!=null and original.get_width()==256,"Missing original livery reference"): return
            var glazing := candidate.next_pass as ShaderMaterial
            if glazing and glazing.next_pass:
                var reflection := glazing.next_pass as ShaderMaterial
                if not check(reflection.get_shader_parameter("vehicle_damage_enabled")
                        and reflection.get_shader_parameter("vehicle_undamaged_paint")==original,
                        "Surface/reflection damage references differ"): return
            material=candidate
            break
    if not check(material!=null,"Live vehicle damage material missing"): return
    if not await probe(material): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Damage material retained native resources"): return
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    print("ROADWARS_DAMAGE_MATERIAL_OK")
    quit()
