extends SceneTree

var host
var output := ""
var shared_structures := {}

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func step(command: String) -> bool:
    return check(host.frontend_test_step(0, "") and host.frontend_test_step(.31, command),
        "Vehicle finish navigation failed: " + command)

func select_row(index: int) -> bool:
    for attempt in 12:
        var selected: int = host.get_competition_state().get("garage_selected",-1)
        if selected == index: return true
        if not step("down" if selected<index else "up"): return false
    return check(false,"Garage row selection failed")

func check_repaints() -> bool:
    # Use real Single/Garage transactions: paint-store preview objects are spray guns.
    host.restart_smoke_scene()
    host.set_process(false)
    for page in 6:
        if host.get_frontend_screen() == "main_menu": break
        if not step("accept"): return false
    for command in ["right","accept","accept","down","accept","accept"]:
        if not step(command): return false
    for frame in 240:
        if host.get_frontend_screen() != "loading": break
        if not host.frontend_test_step(.05,""): return false
    if not check(host.get_frontend_screen() == "modify_vehicle","Single garage unavailable"): return false
    for paint in range(1,7):
        if not select_row(5) or not step("accept") or not select_row(0): return false
        for attempt in 6:
            var rows: Array = host.get_competition_state().get("garage_rows",[])
            if str(rows[0]).ends_with(str(paint)): break
            if not step("right"): return false
        if not select_row(host.get_competition_state().get("garage_rows",[]).size()-1): return false
        if not step("accept"): return false
        if not check(host.get_competition_state().get("garage_paint",0) == paint,
                "Paint purchase did not install selected livery"): return false
        if not step("back"): return false
        if not await capture("repaint-%d" % paint): return false
        if audit().x<0: return false
    print("VEHICLE_FINISH six live repaints retain finish masks")
    return true

func capture(label: String) -> bool:
    for frame in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    return check(root.get_texture().get_image().save_png(output.path_join(label+".png")) == OK,
        "Vehicle finish capture failed")

func audit() -> Vector2:
    var tiles := {}
    var wheels := 0
    for node in host.find_children("*", "MeshInstance3D", true, false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        for surface in node.mesh.get_surface_count():
            var material := node.get_active_material(surface) as ShaderMaterial
            if not material: continue
            var code: String = material.shader.code
            var structure_normal: Texture2D
            if "vec4 masks = vehicle_body_finish(UV);" in code or "vec3 tread_slope" in code:
                var normal=material.get_shader_parameter("vehicle_structure_normal") as Texture2D
                var orm=material.get_shader_parameter("vehicle_structure_orm") as Texture2D
                structure_normal=normal
                if not check(material.get_shader_parameter("vehicle_structure_enabled")
                    and normal!=null and orm!=null and normal.get_size()==Vector2(1024,768)
                    and orm.get_size()==Vector2(1024,768),"Shared structural PBR maps missing"):
                    return Vector2(-1,-1)
                shared_structures[normal.get_instance_id()]=true
            if "vec4 masks = vehicle_body_finish(UV);" in code:
                var texture := material.get_shader_parameter("vehicle_finishes") as Texture2D
                if not check(texture != null and texture.get_width() == 1024
                        and texture.get_image().has_mipmaps(), "Body coverage missing"):
                    return Vector2(-1,-1)
                var tile: Vector2 = material.get_shader_parameter("finish_tile")
                tiles[tile] = true
                var reflection := material.next_pass as ShaderMaterial
                if not check(reflection != null and "uniform bool whole_glass" in reflection.shader.code,
                        "Missing smoked-glass pass"): return Vector2(-1,-1)
                if not check("depth_draw_opaque" in reflection.shader.code and "ALPHA =" not in reflection.shader.code,
                        "Vehicle glazing must block the road behind it"): return Vector2(-1,-1)
                if not check(reflection.get_shader_parameter("finish_tile") == tile,
                        "Glass coverage disagrees with opaque body"): return Vector2(-1,-1)
                if not check(reflection.get_shader_parameter("vehicle_structure_enabled")
                    and reflection.get_shader_parameter("vehicle_structure_normal")==structure_normal,
                    "Opaque glass did not share the structural material library"): return Vector2(-1,-1)
                reflection=reflection.next_pass as ShaderMaterial
                if not check(reflection == null, "Vehicle still has a screen-reflection pass"):
                    return Vector2(-1,-1)
            if "vec3 tread_slope" in code: wheels += 1
    if not check(tiles.size() == 1 and wheels > 0, "Missing body or wheel finish: tiles=%s wheels=%d" % [tiles,wheels]):
        return Vector2(-1,-1)
    return tiles.keys()[0]

func run() -> void:
    root.unfocusable = true
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-output="): output=argument.trim_prefix("--capture-output=")
    if not check(not output.is_empty(), "Capture directory required"): return
    DirAccess.make_dir_recursive_absolute(output)
    host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not check(host.graphics_test_apply({"pipeline":1,"preset":1},false), "Enhanced unavailable"): return
    var visited := {}
    for index in 12:
        if not check(host.preview_frontend_screen("select_character",1.0,""), "Character preview failed"): return
        if index >= 6 and not step("down"): return
        for column in index % 6:
            if not step("right"): return
        if not step("accept"): return
        if not check(host.preview_frontend_screen("modify_vehicle",3.0,""), "Garage preview failed"): return
        if not await capture("character-%02d" % index): return
        var tile := audit()
        if tile.x < 0: return
        visited[tile]=true
        print("VEHICLE_FINISH chassis=",index," tile=",tile)
    if not check(visited.size() == 12, "Roster did not cover twelve chassis layouts"): return
    if not check(shared_structures.size()==1,"Chassis duplicated the shared PBR library"): return
    if not await check_repaints(): return
    root.remove_child(host)
    if not check(host.get_live_rids() == 0, "Vehicle finishes retained render resources"): return
    host.free()
    host=null
    # Dummy audio still retires queued playback on its mixer thread in real time.
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    print("ROADWARS_VEHICLE_FINISH_OK")
    quit()
