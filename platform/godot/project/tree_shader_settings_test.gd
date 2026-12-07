extends SceneTree

func _initialize() -> void:
    call_deferred("run")

func run() -> void:
    var ok := true
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    ok = host.graphics_test_apply({"pipeline": 1, "tree_shader": false}, true) and ok
    root.remove_child(host)
    host.free()
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    ok = host.get_graphics_state().pipeline == 1 and not host.get_graphics_state().tree_shader and ok
    for preset in [0, 1, 2]:
        ok = host.graphics_test_apply({"preset": preset}, false) and ok
        ok = not host.get_graphics_state().tree_shader and ok
    ok = host.preview_frontend_screen("graphics", 1.0, "") and ok
    ok = host.frontend_test_select_option("tree_shader") and ok
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output=") and DisplayServer.get_name() != "headless":
            for i in 4:
                await process_frame
                await RenderingServer.frame_post_draw
            var directory := arg.trim_prefix("--capture-output=")
            DirAccess.make_dir_recursive_absolute(directory)
            ok = root.get_texture().get_image().save_png(directory.path_join("tree-settings.png")) == OK and ok
    root.remove_child(host)
    host.free()
    var cfg := ConfigFile.new()
    ok = cfg.load("user://graphics.cfg") == OK and ok
    ok = cfg.has_section_key("graphics", "tree_shader") and not cfg.get_value("graphics", "tree_shader") and ok
    cfg.erase_section_key("graphics", "tree_shader")
    ok = cfg.save("user://graphics.cfg") == OK and ok
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    ok = host.get_graphics_state().tree_shader and ok
    root.remove_child(host)
    ok = host.get_live_rids() == 0 and ok
    host.free()
    if ok:
        print("ROADWARS_TREE_SETTINGS_OK")
    else:
        push_error("Tree shader settings persistence or migration failed")
    quit(0 if ok else 1)
