extends SceneTree

var host
var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func read_frame(viewport: SubViewport) -> Image:
    for frame in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    return viewport.get_texture().get_image()

func probe(source: ShaderMaterial) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(256,256)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var eye := Camera3D.new()
    viewport.add_child(eye)
    var light := DirectionalLight3D.new()
    light.light_energy=.25
    viewport.add_child(light)
    var wheel := MeshInstance3D.new()
    var quad := QuadMesh.new()
    quad.size=Vector2(2,2)
    var arrays := quad.surface_get_arrays(0)
    var uv: PackedVector2Array=arrays[Mesh.ARRAY_TEX_UV]
    for i in uv.size(): uv[i]=Vector2(uv[i].x*54.0/256.0,-uv[i].y*54.0/256.0)
    arrays[Mesh.ARRAY_TEX_UV]=uv
    var mesh := ArrayMesh.new()
    mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
    wheel.mesh=mesh
    wheel.position.z=-3
    var material := source.duplicate() as ShaderMaterial
    material.next_pass=null
    var grey := Image.create(4,4,false,Image.FORMAT_RGBA8)
    grey.fill(Color(.3,.3,.3))
    material.set_shader_parameter("diffuse_map",ImageTexture.create_from_image(grey))
    material.set_shader_parameter("original_vertex_override",Vector4(1,1,1,1))
    material.set_shader_parameter("vehicle_directional_specular",1.0)
    material.set_shader_parameter("interior_lit",false)
    wheel.material_override=material
    viewport.add_child(wheel)
    var results := []
    for angle in [-45,-20,0,20,45]:
        var radians := deg_to_rad(float(angle))
        eye.position=wheel.position+Vector3(sin(radians)*3,0,cos(radians)*3)
        eye.look_at(wheel.position)
        material.set_shader_parameter("wheel_shine_strength",0.0)
        var off := await read_frame(viewport)
        material.set_shader_parameter("wheel_shine_strength",.14)
        var on := await read_frame(viewport)
        var ring := 0
        var accents := 0
        var peak := 0.0
        var rubber_difference := 0.0
        for y in range(0,256,2):
            for x in range(0,256,2):
                var screen := Vector2(x+.5,y+.5)
                var origin := eye.project_ray_origin(screen)
                var direction := eye.project_ray_normal(screen)
                var point := origin+direction*((-3.0-origin.z)/direction.z)
                if absf(point.x)>.98 or absf(point.y)>.98: continue
                var radius := Vector2(point.x,point.y).length()*27.0
                var delta := on.get_pixel(x,y).srgb_to_linear()-off.get_pixel(x,y).srgb_to_linear()
                var positive := maxf(delta.r,maxf(delta.g,delta.b))
                if radius>11.5 and radius<16.5:
                    ring+=1
                    peak=maxf(peak,positive)
                    if positive>.012: accents+=1
                elif radius>22 and radius<25:
                    rubber_difference=maxf(rubber_difference,maxf(absf(delta.r),maxf(absf(delta.g),absf(delta.b))))
        var fraction := float(accents)/maxi(ring,1)
        if not check(fraction<.18,"Wheel shine spread across too much of the rim"): return false
        results.append({"angle":angle,"peak":peak,"fraction":fraction,"rubber":rubber_difference})
        if not output.is_empty():
            off.save_png(output.path_join("wheel-%d-off.png" % angle))
            on.save_png(output.path_join("wheel-%d-on.png" % angle))
        if not check(rubber_difference<.002,"Wheel shine escaped onto rubber"): return false
    viewport.free()
    print("WHEEL_SHINE angular samples=",results)
    var selective := maxf(results[1].peak,results[3].peak)
    var oblique := maxf(results[0].peak,results[4].peak)
    return check(selective>.015 and selective>oblique*1.5,
        "Wheel accent did not select a reflection angle")

func run() -> void:
    root.unfocusable=true
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-output="): output=argument.trim_prefix("--capture-output=")
    host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not check(host.graphics_test_apply({"pipeline":1,"preset":1},false),"Enhanced unavailable"): return
    if not check(host.preview_frontend_screen("modify_vehicle",3.0,""),"Garage unavailable"): return
    for frame in 4: await process_frame
    var material: ShaderMaterial
    for node in host.find_children("*","MeshInstance3D",true,false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        var candidate := node.get_active_material(0) as ShaderMaterial
        if candidate and "uniform float wheel_shine_strength" in candidate.shader.code:
            material=candidate
            break
    if not check(material!=null,"Wheel shine material missing"): return
    if not await probe(material): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Wheel shine retained render resources"): return
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    print("ROADWARS_WHEEL_SHINE_OK")
    quit()
