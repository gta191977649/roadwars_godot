extends SceneTree
var host
var failed := false
func _initialize() -> void:
    call_deferred("run_test")
func require(value: bool, message: String) -> bool:
    if not value:
        failed = true
        push_error(message)
        quit(1)
    return value
func step(command: String = "", elapsed: float = .31) -> bool:
    if not require(host.frontend_test_step(0, "") and host.frontend_test_step(elapsed, command),
                   "Frontend style input failed: " + command):
        return false
    await process_frame
    return true
func capture(name: String) -> void:
    if DisplayServer.get_name() == "headless":
        return
    await RenderingServer.frame_post_draw
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-dir="):
            require(root.get_texture().get_image().save_png(arg.trim_prefix("--capture-dir=").path_join(
                "style_" + name + ".png")) == OK, "Cannot capture frontend style")
func click(x: float, y: float) -> void:
    host.set_process(true)
    var event := InputEventMouseButton.new()
    var scale: float = minf(root.size.x / 640.0, root.size.y / 480.0)
    event.position = (Vector2(root.size) - Vector2(640, 480) * scale) / 2 + Vector2(x, y) * scale
    event.button_index = MOUSE_BUTTON_LEFT
    event.pressed = true
    root.push_input(event)
    event = event.duplicate()
    event.pressed = false
    root.push_input(event)
    for frame in range(3):
        await process_frame
    host.set_process(false)
func run_test() -> void:
    root.size = Vector2i(960, 540)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    for page in range(6):
        if host.get_frontend_screen() == "main_menu":
            break
        if not await step("accept"):
            return
    if not await step("down") or not await step("accept"):
        return
    if not require(host.get_competition_state().get("frontend_assertion", "") != "",
                   "Unsupported Multiplayer must open the notice"):
        return
    await capture("assertion_notice")
    await click(320, 315)
    if not require(host.get_competition_state().get("frontend_assertion", "") != "",
                   "Obsolete assertion button must not dismiss the original notice"):
        return
    await click(320, 257)
    if not require(host.get_competition_state().get("frontend_assertion", "") == "",
                   "Original notice OK hitbox must dismiss assertion"):
        return
    if not await step("up") or not await step("right") or not await step("accept") or not await step("accept"):
        return
    if not require(host.get_frontend_screen() == "select_track", "Track selection missing"):
        return
    if not await step("", .31):
        return
    await capture("track")
    if not await step("accept") or not require(host.get_frontend_screen() == "start_race_summary",
                                               "Single Race summary missing"):
        return
    if not await step("", .31):
        return
    await capture("summary_garage")
    if not await step("right", 0) or not await step("", .045):
        return
    await capture("summary_half")
    if not await step("", .045):
        return
    await capture("summary_start")
    host.queue_free()
    await process_frame
    # Dummy audio mixing also needs time to retire native playback references.
    await create_timer(.2).timeout
    if not failed:
        print("ROADWARS_FRONTEND_STYLE_SMOKE_OK: original notice/hitbox, Track, Summary and icon transition")
        quit(0)
