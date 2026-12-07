extends SceneTree

var host: Node
var failed := false
var capture_dir := ""

func _initialize() -> void:
    call_deferred("run_test")

func require(ok: bool, message: String) -> bool:
    if not ok:
        failed = true
        push_error(message)
    return ok

func logical_pixel(point: Vector2) -> Vector2:
    var scale := minf(root.size.x / 640.0, root.size.y / 480.0)
    return (Vector2(root.size) - Vector2(640, 480) * scale) / 2 + point * scale

func click(point: Vector2) -> void:
    host.set_process(true)
    for down in [true, false]:
        var event := InputEventMouseButton.new()
        event.position = logical_pixel(point)
        event.button_index = MOUSE_BUTTON_LEFT
        event.pressed = down
        root.push_input(event)
        await process_frame
    for frame in 3:
        await process_frame
    host.set_process(false)

func verify_native_layout(screen: String) -> bool:
    var scale := minf(root.size.x / 640.0, root.size.y / 480.0)
    var cover := maxf(root.size.x / 640.0, root.size.y / 480.0)
    var count := 0
    for node in host.find_children("Image", "TextureRect", true, false):
        if not node.is_visible_in_tree():
            continue
        var transform: Transform2D = node.get_global_transform_with_canvas()
        # Determinant ignores the authored glyph shear and needle rotation.
        var area := absf(transform.determinant())
        var fitted := absf(area - scale * scale) < .001
        var background: bool = node.size == Vector2(640, 480)
        var covered: bool = background and absf(area - cover * cover) < .001
        var filled: bool = background and absf(area - root.size.x * root.size.y / (640.0 * 480)) < .001
        if not require(fitted or covered or filled, "Distorted UI on " + screen + " at " + str(root.size)):
            return false
        count += 1
    return require(count > 0, "No native UI on " + screen)

func capture(screen: String) -> void:
    if DisplayServer.get_name() == "headless" or capture_dir.is_empty():
        return
    await RenderingServer.frame_post_draw
    var picture := root.get_texture().get_image()
    if screen in ["publisher_1", "publisher_2", "intro", "title", "info", "loading"]:
        var points := [Vector2i(1, root.size.y / 2), Vector2i(root.size.x - 2, root.size.y / 2)]
        if root.size.x * 3 < root.size.y * 4:
            points = [Vector2i(root.size.x / 2, 1), Vector2i(root.size.x / 2, root.size.y - 2)]
        for point in points:
            var colour := picture.get_pixelv(point)
            require(colour.r < .004 and colour.g < .004 and colour.b < .004, "Startup border must be black: " + screen)
    require(picture.save_png(capture_dir.path_join(
        "responsive_%s_%dx%d.png" % [screen, root.size.x, root.size.y])) == OK, "Capture failed")

func run_test() -> void:
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-dir="):
            capture_dir = arg.trim_prefix("--capture-dir=")
    root.size = Vector2i(640, 480)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    var sizes := [Vector2i(640, 480), Vector2i(960, 540), Vector2i(1280, 800),
                  Vector2i(1260, 540), Vector2i(1920, 540), Vector2i(720, 720),
                  Vector2i(480, 960), Vector2i(160, 900), Vector2i(900, 160), Vector2i(320, 240)]
    var screens := ["publisher_1", "publisher_2", "intro", "title", "info", "main_menu", "select_option", "select_controller",
                    "select_character", "select_track", "season_type", "select_league",
                    "host_or_join", "select_connection", "select_session", "create_season",
                    "load_season", "graphics", "sound", "game", "keyboard", "joystick",
                    "start_race_summary", "race_results", "standings", "season_results",
                    "loading", "dialog", "pause", "modify_vehicle", "victory", "defeat"]
    for screen in screens:
        if not require(host.preview_frontend_screen(screen, 1.0 if screen.begins_with("publisher_") else 4.0, ""), "Preview failed: " + screen):
            break
        var ticks = host.get_simulation_ticks()
        # Resize retained commands without re-running the page's draw routine.
        for size in sizes:
            root.size = size
            await process_frame
            host.present_test_frame()
            if not verify_native_layout(screen):
                break
            if not require(host.get_frontend_screen() == screen and host.get_simulation_ticks() == ticks,
                           "Resize changed page or simulation"):
                break
            if screen in ["publisher_1", "publisher_2", "intro", "main_menu", "graphics", "modify_vehicle", "dialog", "title", "start_race_summary", "loading"] and size in [Vector2i(960, 540), Vector2i(1920, 540), Vector2i(480, 960)]:
                await capture(screen)
        if failed:
            break
        print("RESPONSIVE_SCREEN_OK ", screen)
    var variants := {
        "modify_vehicle": ["tires", "drive_train", "weapons", "armor", "repair", "paint"],
        "pause": ["Single Race", "Single Race No Replay", "Single Race Over", "Single Race Over No Replay", "Season Race", "Season Race No Replay", "Season Race Over", "Season Race Over No Replay", "Multiplayer", "Multiplayer Over", "Multiplayer Over Join"],
        "race_results": ["dnf"], "season_results": ["join"],
        "load_season": ["empty"], "select_session": ["empty"],
        "loading": ["empty", "complete"], "dialog": ["delete_season", "downgrade_item"]
    }
    for screen in variants:
        for variant in variants[screen]:
            if not require(host.preview_frontend_screen(screen, 2.0, variant), "Variant failed: " + screen + "/" + variant):
                break
            for size in [Vector2i(960, 540), Vector2i(1920, 540), Vector2i(480, 960)]:
                root.size = size
                await process_frame
                host.present_test_frame()
                if not verify_native_layout(screen + "/" + variant):
                    break
            print("RESPONSIVE_VARIANT_OK ", screen, " / ", variant)
    # Actual modal geometry and clicks must share the same fitted coordinates.
    for size in [Vector2i(960, 540), Vector2i(1920, 540), Vector2i(480, 960), Vector2i(160, 900)]:
        root.size = size
        await process_frame
        if not require(host.preview_frontend_screen("main_menu", 1.0, ""), "Menu setup failed"):
            break
        host.frontend_test_step(0, "down")
        host.frontend_test_step(0, "")
        host.frontend_test_step(.31, "accept")
        if not require(host.get_competition_state().get("frontend_assertion", "") != "", "Notice setup failed"):
            break
        await click(Vector2(320, 257))
        if not require(host.get_competition_state().get("frontend_assertion", "") == "", "Resized notice click missed"):
            break
    host.queue_free()
    await process_frame
    await create_timer(.2).timeout
    if not failed:
        print("ROADWARS_RESPONSIVE_UI_SMOKE_OK")
    quit(1 if failed else 0)
