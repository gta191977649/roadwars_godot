extends SceneTree
# Fixed native GUI workload; portable game state and Godot resource ownership remain intact.
func _initialize() -> void:
    call_deferred("run")

func run() -> void:
    root.size = Vector2i(1280,720)
    Engine.max_fps = 120
    var output := ""
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--efficiency-output="): output = argument.trim_prefix("--efficiency-output=")
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    root.size = Vector2i(1280,720)
    var result := {}
    for screen in ["main_menu","graphics","race_results"]:
        if not host.preview_frontend_screen(screen,4.0,""):
            push_error("Cannot create UI efficiency fixture")
            quit(1)
            return
        for i in 60:
            host.frontend_test_step(0.0,"")
            await process_frame
        var before: Dictionary = host.get_presentation_state()
        var calls := 0.0
        var elapsed := 0
        for i in 120:
            var start := Time.get_ticks_usec()
            host.frontend_test_step(0.0,"")
            elapsed += Time.get_ticks_usec()-start
            await process_frame
            calls += Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)
        var after: Dictionary = host.get_presentation_state()
        var metrics := image_metrics(host)
        result[screen] = {"host_us_mean":elapsed/120.0,"draw_calls_mean":calls/120.0,
                          "visible_images":metrics.visible,"distinct_materials":metrics.materials,
                          "ui_updates":int(after.get("native_ui_updates",-1))-int(before.get("native_ui_updates",0)),
                          "scene_visits":int(after.get("scene_sync_visits",-1))-int(before.get("scene_sync_visits",0))}
        await RenderingServer.frame_post_draw
        root.get_texture().get_image().save_png(output.trim_suffix(".json")+"_"+screen+".png")
    root.remove_child(host)
    if host.get_live_rids() != 0:
        push_error("UI efficiency fixture leaked owned resources")
        quit(1)
        return
    host.free()
    # Let the native audio mixer retire the last menu playback before engine shutdown.
    await create_timer(0.2).timeout
    for i in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    var file := FileAccess.open(output,FileAccess.WRITE)
    file.store_string(JSON.stringify(result))
    file.close()
    file = null
    print("ROADWARS_UI_EFFICIENCY_OK ",result)
    quit(0)

func image_metrics(host: Node) -> Dictionary:
    var nodes: Array = host.find_children("Image","TextureRect",true,false)
    var materials := {}
    var visible := 0
    for node in nodes:
        if node.is_visible_in_tree():
            visible += 1
            if node.material: materials[node.material.get_instance_id()] = true
    return {"visible":visible,"materials":materials.size()}
