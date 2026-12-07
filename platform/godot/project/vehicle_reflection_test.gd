extends SceneTree

var host
var out := ""
var camera: Camera3D
var invalid_wheel_pass := false

func _initialize():
    call_deferred("run")

func frame() -> Image:
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func passes(node: Node) -> Dictionary:
    var result := {}
    for mesh in node.find_children("*","MeshInstance3D",true,false):
        if not mesh.is_visible_in_tree() or not mesh.mesh: continue
        for i in mesh.mesh.get_surface_count():
            var mat := mesh.get_active_material(i) as ShaderMaterial
            if not mat: continue
            var holder := mat
            var pass_ := holder.next_pass as ShaderMaterial
            while pass_ and "uniform vec2 glass_lens" not in pass_.shader.code:
                holder=pass_
                pass_=holder.next_pass as ShaderMaterial
            if not pass_ or "uniform vec2 glass_lens" not in pass_.shader.code: continue
            if "vec3 tread_slope" in mat.shader.code and not pass_.get_shader_parameter("wheel_atlas"):
                invalid_wheel_pass=true
            result[holder]=pass_
    return result

func compare(scene: String, layers: Dictionary) -> bool:
    for mat in layers: mat.next_pass=null
    var off := await frame()
    for mat in layers: mat.next_pass=layers[mat]
    var on := await frame()
    var changed := 0
    for y in range(0,on.get_height(),2):
        for x in range(0,on.get_width(),2):
            var d := on.get_pixel(x,y)-off.get_pixel(x,y)
            if maxf(absf(d.r),maxf(absf(d.g),absf(d.b)))>.008: changed+=1
    if not out.is_empty():
        off.save_png(out.path_join(scene+"-off.png"))
        on.save_png(out.path_join(scene+"-on.png"))
    print("VEHICLE_SSR ",scene," materials=",layers.size()," changed samples=",changed)
    return changed>=4

# A view ray from the centre of the tilted pane reflects sideways towards the
# coloured box. Changing that off-centre target must change the centre pixel.
func colour_probe(layer: ShaderMaterial) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(256,192)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var eye := Camera3D.new()
    viewport.add_child(eye)
    var pane := MeshInstance3D.new()
    pane.mesh=QuadMesh.new()
    pane.mesh.size=Vector2(2,2)
    pane.position=Vector3(0,0,-5)
    pane.rotation.y=PI*.25
    var base := StandardMaterial3D.new()
    base.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    base.albedo_color=Color(.06,.06,.06)
    base.next_pass=layer.duplicate()
    base.next_pass.set_shader_parameter("reflection_energy",1.0)
    base.next_pass.set_shader_parameter("vehicle_damage_enabled",false)
    base.next_pass.set_shader_parameter("wheel_atlas",false)
    base.next_pass.set_shader_parameter("finish_metal_a",Vector4.ZERO)
    base.next_pass.set_shader_parameter("finish_metal_b",Vector4.ZERO)
    base.next_pass.set_shader_parameter("coverage_scale",1.0)
    base.next_pass.set_shader_parameter("vertex_alpha_override",1.0)
    base.next_pass.set_shader_parameter("finish_tile",Vector2(-1,-1))
    base.next_pass.set_shader_parameter("glass_lens",Vector2(1,0))
    base.next_pass.set_shader_parameter("diffuse_map",null)
    base.next_pass.set_shader_parameter("alpha_cutoff",0)
    pane.material_override=base
    viewport.add_child(pane)
    var target := MeshInstance3D.new()
    target.mesh=BoxMesh.new()
    target.mesh.size=Vector3(.6,2,.9)
    target.position=Vector3(2,0,-5)
    var pigment := StandardMaterial3D.new()
    pigment.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    target.material_override=pigment
    viewport.add_child(target)
    var samples := []
    for colour in [Color.RED,Color.BLUE]:
        pigment.albedo_color=colour
        await frame()
        var im := viewport.get_texture().get_image()
        samples.append(im.get_pixelv(im.get_size()/2))
    # The blue target stays fixed while only the finish changes.
    base.next_pass.set_shader_parameter("glass_lens",Vector2(0,1))
    await frame()
    var lens := viewport.get_texture().get_image().get_pixel(128,96)
    var paint_mask := Image.create(2,2,false,Image.FORMAT_RGB8)
    paint_mask.fill(Color.BLACK)
    base.next_pass.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(paint_mask))
    base.next_pass.set_shader_parameter("finish_tile",Vector2.ZERO)
    await frame()
    var paint := viewport.get_texture().get_image().get_pixel(128,96)
    # The exact same glass/lens pass on a pure trim texel must leave the base alone.
    var trim_image := Image.create(2,2,false,Image.FORMAT_RGB8)
    trim_image.fill(Color.BLUE)
    base.next_pass.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(trim_image))
    base.next_pass.set_shader_parameter("finish_tile",Vector2.ZERO)
    await frame()
    var trim := viewport.get_texture().get_image().get_pixel(128,96)
    # Metal receives its own response even on the same black enamel mask.
    base.next_pass.set_shader_parameter("vehicle_finishes",ImageTexture.create_from_image(paint_mask))
    base.next_pass.set_shader_parameter("finish_metal_a",Vector4(0,0,256,256))
    await frame()
    var metal := viewport.get_texture().get_image().get_pixel(128,96)
    base.next_pass.set_shader_parameter("finish_metal_a",Vector4.ZERO)
    base.next_pass.set_shader_parameter("finish_tile",Vector2(-1,-1))
    base.next_pass.set_shader_parameter("glass_lens",Vector2.ZERO)
    base.next_pass.set_shader_parameter("wheel_atlas",true)
    # The same reflected target must appear on a hub but never on the tire tread.
    var arrays := pane.mesh.surface_get_arrays(0)
    var coordinates: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
    for i in coordinates.size(): coordinates[i]=Vector2(27.0/256.0,-27.0/256.0)
    arrays[Mesh.ARRAY_TEX_UV]=coordinates
    var wheel_mesh := ArrayMesh.new()
    wheel_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
    pane.mesh=wheel_mesh
    await frame()
    var rim := viewport.get_texture().get_image().get_pixel(128,96)
    for i in coordinates.size(): coordinates[i]=Vector2(.5,-.90)
    arrays[Mesh.ARRAY_TEX_UV]=coordinates
    var tread_mesh := ArrayMesh.new()
    tread_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
    pane.mesh=tread_mesh
    await frame()
    var rubber := viewport.get_texture().get_image().get_pixel(128,96)
    base.next_pass=null
    await frame()
    var bare := viewport.get_texture().get_image().get_pixel(128,96)
    viewport.free()
    print("VEHICLE_SSR probe=",samples," lens=",lens," paint=",paint,
        " metal=",metal," rim=",rim," rubber=",rubber)
    var glass: Color = samples[1]
    var glass_response := glass.srgb_to_linear().b - bare.srgb_to_linear().b
    return (samples[0].r > samples[1].r + .03 and glass_response > .074
        and glass.b > paint.b and lens.b > bare.b and paint.b > bare.b and trim == bare
        and metal.b > paint.b and rim.b > bare.b and rubber == bare)

func glass_probe(layer: ShaderMaterial) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(128,128)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var eye := Camera3D.new()
    viewport.add_child(eye)
    var pane := MeshInstance3D.new()
    pane.mesh=QuadMesh.new()
    pane.mesh.size=Vector2(2,2)
    pane.position.z=-3
    var glazing := layer.duplicate() as ShaderMaterial
    glazing.next_pass=null
    glazing.set_shader_parameter("vehicle_track_glass",false)
    glazing.set_shader_parameter("has_cover",false)
    glazing.set_shader_parameter("cloud_shadow_strength",0.0)
    glazing.set_shader_parameter("whole_glass",true)
    glazing.set_shader_parameter("diffuse_map",null)
    glazing.set_shader_parameter("coverage_scale",1.0)
    glazing.set_shader_parameter("vertex_alpha_override",1.0)
    glazing.set_shader_parameter("alpha_cutoff",0.0)
    pane.material_override=glazing
    viewport.add_child(pane)
    var background := MeshInstance3D.new()
    background.mesh=QuadMesh.new()
    background.mesh.size=Vector2(4,4)
    background.position.z=-4
    var pigment := StandardMaterial3D.new()
    pigment.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    background.material_override=pigment
    viewport.add_child(background)
    var samples := []
    for colour in [Color.RED,Color.BLUE]:
        pigment.albedo_color=colour
        await frame()
        samples.append(viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear())
    var sun := DirectionalLight3D.new()
    sun.light_energy=3.0
    viewport.add_child(sun)
    glazing.set_shader_parameter("vehicle_directional_specular",0.0)
    await frame()
    var overcast := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    glazing.set_shader_parameter("vehicle_directional_specular",1.0)
    await frame()
    var sunny := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    pane.visible=false
    await frame()
    var unobstructed := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    viewport.free()
    print("VEHICLE_GLASS blocked backgrounds=",samples," unobstructed=",unobstructed)
    print("VEHICLE_GLASS directional specular off=",overcast," on=",sunny)
    return (samples[0].is_equal_approx(samples[1]) and samples[0].r<.03
        and samples[0].g<.03 and samples[0].b<.03 and unobstructed.b>.8
        and sunny.r+sunny.g+sunny.b > overcast.r+overcast.g+overcast.b+.08)

func run():
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): out=arg.trim_prefix("--capture-output=")
    if not out.is_empty(): DirAccess.make_dir_recursive_absolute(out)
    host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    var race := "--race" in OS.get_cmdline_user_args()
    if race:
        host.restart_smoke_scene()
        for i in 4: host.competition_test_step(1.0/60,true)
        var car=host.get_node("Presentation/Animal")
        camera=host.get_node("Presentation/Camera")
        var pts := []
        for name_ in ["Tire1","Tire2","Tire3","Tire4"]:
            for wheel in car.get_node(name_).find_children("*","MeshInstance3D",true,false):
                if wheel.is_visible_in_tree():
                    pts.append((wheel.global_transform*wheel.get_aabb()).get_center())
                    break
        var mid: Vector3=(pts[0]+pts[1]+pts[2]+pts[3])*.25
        var fore: Vector3=(pts[0]+pts[1]-pts[2]-pts[3]).normalized()
        var side: Vector3=(pts[1]-pts[0]).normalized()
        camera.global_position=mid+fore*2.6+side*3.6+Vector3.UP*1.45
        camera.look_at(mid+Vector3.UP*.38)
        host.sync_preview_camera_lights()
    else:
        host.preview_frontend_screen("modify_vehicle",3.0,"")
    await frame()
    var layers := passes(host)
    var ok := not layers.is_empty() and not invalid_wheel_pass
    if ok: ok=await compare("race" if race else "garage",layers)
    if race and not layers.is_empty():
        var probe := await colour_probe(layers.values()[0])
        var glazing_ok := false
        for holder in layers:
            if "Smoked black glazing" in holder.shader.code:
                glazing_ok=await glass_probe(holder)
                break
        host.classic_graphics_debug({"enhanced":false})
        var cleared := passes(host).is_empty()
        ok=ok and probe and glazing_ok and cleared
    root.remove_child(host)
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    if ok: print("ROADWARS_REFLECTION_OK")
    quit(0 if ok else 1)
