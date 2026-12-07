extends SceneTree

func _initialize() -> void: call_deferred("run")

func projected_area(mesh: ArrayMesh) -> float:
    var total := 0.0
    for surface in mesh.get_surface_count():
        var arrays := mesh.surface_get_arrays(surface)
        var p: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var ix: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
        for i in range(0,ix.size(),3):
            total += absf((p[ix[i+1]]-p[ix[i]]).cross(p[ix[i+2]]-p[ix[i]]).y)*.5
    return total

func draw_frames(count: int) -> void:
    for i in count:
        await process_frame
        await RenderingServer.frame_post_draw

func verify_geometry(host: Node, surface: MeshInstance3D) -> bool:
    var source: ArrayMesh = surface.get("source_mesh")
    var waves: ArrayMesh = surface.get("wave_mesh")
    if not source or not waves or source == waves or surface.mesh != waves: return false
    var id := waves.get_instance_id()
    var arrays := waves.surface_get_arrays(0)
    var p: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var ix: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
    var weights: PackedFloat32Array = arrays[Mesh.ARRAY_CUSTOM0]
    if weights.size() != p.size()*3: return false
    var pinned := 0
    var moving := 0
    for i in p.size():
        if weights[i*3] < .0001: pinned += 1
        if weights[i*3] > .99: moving += 1
    for i in range(0,ix.size(),3):
        for j in 3:
            if p[ix[i+j]].distance_to(p[ix[i+(j+1)%3]]) > 2.001: return false
    var error := absf(projected_area(waves)/projected_area(source)-1.0)
    print("TUNNEL_WAVE_GEOMETRY vertices=",p.size()," triangles=",ix.size()/3,
        " pinned=",pinned," moving=",moving," area_relative_error=",error)
    if error > .00001 or pinned < 4 or moving < 4: return false
    if not waves.get_aabb().is_equal_approx(source.get_aabb()): return false
    if surface.extra_cull_margin < .5: return false
    for i in 3:
        host.classic_graphics_debug({"enhanced":false,"view":1})
        if surface.mesh != source: return false
        host.classic_graphics_debug({"enhanced":true,"view":0})
        if surface.mesh.get_instance_id() != id: return false
    var mat := surface.get_active_material(0) as ShaderMaterial
    var seconds: float = mat.get_shader_parameter("water_seconds")
    await draw_frames(8)
    if surface.mesh.get_instance_id() != id or mat.get_shader_parameter("water_seconds") != seconds:
        return false
    if not host.competition_test_step(.1,true): return false
    if mat.get_shader_parameter("water_seconds") <= seconds: return false
    return host.get_presentation_state().get("model_nodes_consistent",false)

func run() -> void:
    root.unfocusable = true
    var args := OS.get_cmdline_user_args()
    var baseline := "--baseline" in args
    var out := args[-1]
    DirAccess.make_dir_recursive_absolute(out)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1,"render_scale":1.0,"aa":1,"vsync":false},false)
    host.restart_smoke_scene()
    root.size = Vector2i(2560,1440)
    for tick in 30: host.competition_test_step(.1,true)
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    var world: Node3D = host.get_node("Presentation")
    var surface: MeshInstance3D
    for node in world.find_children("*","MeshInstance3D",true,false):
        var mat := node.get_active_material(0) as ShaderMaterial
        if mat and "tunnel_surface_caustic" in mat.shader.code and node.name != "TunnelSunShafts":
            surface = node
            break
    if not surface or (not baseline and not await verify_geometry(host,surface)):
        push_error("Tunnel wave mesh, shoreline, cache or bridge regression")
        quit(1)
        return
    if baseline:
        await draw_frames(8)
        host.competition_test_step(.1,true)
    var camera: Camera3D = world.get_node("Camera")
    camera.global_position = Vector3(-900,-1,265)
    camera.look_at(Vector3(-940,1,265))
    camera.fov = 64
    host.sync_preview_camera_lights()
    var viewport := root.get_viewport_rid()
    RenderingServer.viewport_set_measure_render_time(viewport,true)
    await draw_frames(60)
    var times: Array[float] = []
    for i in 180:
        await draw_frames(1)
        times.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
    times.sort()
    root.get_texture().get_image().save_png(out.path_join("forward.png"))
    camera.global_position = Vector3(-900,6.5,265)
    camera.look_at(Vector3(-950,8.25,265))
    await draw_frames(12)
    root.get_texture().get_image().save_png(out.path_join("waterline.png"))
    host.competition_test_step(2.0,true)
    camera.global_position = Vector3(-900,6.5,265)
    camera.look_at(Vector3(-950,8.25,265))
    await draw_frames(12)
    root.get_texture().get_image().save_png(out.path_join("waterline-later.png"))
    var sum := 0.0
    for t in times: sum += t
    print("TUNNEL_WAVE_GPU mean=",sum/times.size()," p99=",times[178]," max=",times[-1])
    root.remove_child(host)
    host.free()
    await create_timer(.2).timeout
    print("TUNNEL_WAVE_GEOMETRY_OK")
    quit()
