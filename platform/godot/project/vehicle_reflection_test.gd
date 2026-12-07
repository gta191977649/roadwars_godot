extends SceneTree

var host
var out := ""
var camera: Camera3D
var reflective_tire := false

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
            var pass_ := mat.next_pass as ShaderMaterial
            if not pass_ or "uniform vec2 glass_lens" not in pass_.shader.code: continue
            if "#define RW_TIRE" in mat.shader.code: reflective_tire=true
            result[mat]=mat.next_pass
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
    base.next_pass=null
    await frame()
    var bare := viewport.get_texture().get_image().get_pixel(128,96)
    viewport.free()
    print("VEHICLE_SSR probe=",samples," lens=",lens," paint=",paint)
    var glass: Color = samples[1]
    var glass_response := glass.srgb_to_linear().b - bare.srgb_to_linear().b
    return (samples[0].r > samples[1].r + .03 and glass_response > .074
        and glass.b > lens.b and lens.b > paint.b and paint.b > bare.b and trim == bare)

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
    var ok := not layers.is_empty() and not reflective_tire
    if ok: ok=await compare("race" if race else "garage",layers)
    if race and not layers.is_empty():
        var probe := await colour_probe(layers.values()[0])
        host.classic_graphics_debug({"enhanced":false})
        var cleared := passes(host).is_empty()
        ok=ok and probe and cleared
    root.remove_child(host)
    host.free()
    if ok: print("ROADWARS_REFLECTION_OK")
    quit(0 if ok else 1)
