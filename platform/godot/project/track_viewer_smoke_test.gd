extends SceneTree

var host: Node
var failed := false

func _initialize() -> void:
    call_deferred("run_test")

func require(ok: bool, message: String) -> bool:
    if not ok:
        failed = true
        push_error(message)
    return ok

func frames(count: int = 3) -> void:
    for frame in count:
        await process_frame

func key(code: Key, down: bool, character: int = 0, ctrl: bool = false) -> void:
    var event := InputEventKey.new()
    event.keycode = code
    event.physical_keycode = code
    event.pressed = down
    event.unicode = character
    event.ctrl_pressed = ctrl
    Input.parse_input_event(event)

func button(position: Vector2, code: MouseButton, down: bool) -> void:
    var event := InputEventMouseButton.new()
    event.position = position
    event.button_index = code
    event.pressed = down
    Input.parse_input_event(event)

func motion(position: Vector2, relative: Vector2 = Vector2.ZERO) -> void:
    var event := InputEventMouseMotion.new()
    event.position = position
    event.relative = relative
    event.screen_relative = relative
    Input.parse_input_event(event)

func action(values: Dictionary) -> bool:
    return require(host.track_viewer_action(values), "Trackviewer action failed: " + str(values) + " / " + str(host.get_track_viewer_state().get("status")))

func click_ui(identity: String) -> void:
    var positions: Dictionary = host.get_track_viewer_state().ui_positions
    if not require(positions.has(identity), "Missing UI action: " + identity): return
    var point := Vector2(positions[identity][0], positions[identity][1])
    motion(point)
    await frames(2)
    button(point, MOUSE_BUTTON_LEFT, true)
    await frames(2)
    button(point, MOUSE_BUTTON_LEFT, false)
    await frames(2)

func wheel(position: Vector2, shift: bool = false) -> void:
    var event := InputEventMouseButton.new()
    event.position = position
    event.button_index = MOUSE_BUTTON_WHEEL_UP
    event.pressed = true
    event.shift_pressed = shift
    Input.parse_input_event(event)
    event = event.duplicate()
    event.pressed = false
    Input.parse_input_event(event)

func source_vector(value: Array) -> Vector3:
    return Vector3(value[0], value[1], -value[2])

func same_composition(a: Dictionary, b: Dictionary) -> bool:
    for field in ["track", "vehicles", "eye", "yaw", "pitch", "fov", "seconds"]:
        if a[field] != b[field]: return false
    return true

func enter_via_console() -> bool:
    key(KEY_F8, true)
    key(KEY_F8, false)
    await frames()
    if host.get_console_collapsed():
        button(Vector2(22, 22) * host.get_debug_dpi_scale(), MOUSE_BUTTON_LEFT, true)
        await frames(1)
        button(Vector2(22, 22) * host.get_debug_dpi_scale(), MOUSE_BUTTON_LEFT, false)
    await frames()
    var position: Vector2 = host.get_console_input_position()
    button(position, MOUSE_BUTTON_LEFT, true)
    await frames(1)
    button(position, MOUSE_BUTTON_LEFT, false)
    await frames(1)
    for character in "/trackview":
        var code := character.unicode_at(0)
        key(code, true, code)
        await frames(1)
        key(code, false)
        await frames(1)
    key(KEY_ENTER, true)
    await frames(1)
    key(KEY_ENTER, false)
    await frames(8)
    return require(not host.get_track_viewer_state().is_empty(), "/trackview console entry failed")

func run_test() -> void:
    root.size = Vector2i(1280, 720)
    root.unfocusable = true
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    await frames(12)
    var entry_graphics: Dictionary = host.get_graphics_state()
    if not await enter_via_console():
        quit(1)
        return
    require(host.get_node("DebugOverlay").find_children("*", "Control", true, false).is_empty(), "Trackviewer must use ImGui")
    var initial: Dictionary = host.get_track_viewer_state()
    require(initial.vehicles.size() == 1, "Expected initial vehicle")
    wheel(Vector2(640, 360))
    await frames(2)
    require(host.get_track_viewer_state().fov == initial.fov - 2, "Wheel did not adjust FOV")
    var speed: float = host.get_track_viewer_state().fly_speed
    wheel(Vector2(640, 360), true)
    await frames(2)
    require(host.get_track_viewer_state().fly_speed > speed, "Shift+wheel did not adjust speed")
    require(host.get_track_viewer_state().fov == initial.fov - 2, "Speed wheel changed FOV")
    action({"op":"restore", "document":initial})
    await click_ui("inspector_camera")
    var camera_tab: Dictionary = host.get_track_viewer_state()
    require(camera_tab.ui_positions.has("wheel_mode"), "Camera category did not open")
    if camera_tab.ui_positions.has("wheel_mode"):
        await click_ui("wheel_speed")
        require(host.get_track_viewer_state().wheel_mode == 1, "Camera wheel action setting did not change")
        var before_speed: Dictionary = host.get_track_viewer_state()
        wheel(Vector2(640, 360))
        await frames(2)
        require(host.get_track_viewer_state().fly_speed > before_speed.fly_speed, "Selected speed wheel mode was ignored")
        require(host.get_track_viewer_state().fov == before_speed.fov, "Speed mode changed the lens")
    await click_ui("inspector_transform")
    var clock: int = host.get_simulation_ticks()
    await frames(5)
    require(host.get_simulation_ticks() == clock, "Viewer advanced gameplay physics")
    # Narrow workspaces expose the same panels through actual pointer controls.
    var before_resize: Dictionary = host.get_track_viewer_state()
    for size in [Vector2i(480, 960), Vector2i(640, 480), Vector2i(1920, 540)]:
        root.size = size
        await frames(4)
        if size.x < 960 * float(host.get_debug_dpi_scale()):
            for panel in ["Library", "Inspector", "View"]:
                await click_ui(panel)
                var positions: Dictionary = host.get_track_viewer_state().ui_positions
                require(positions.has(panel), "Narrow workspace panel missing")
                var point := Vector2(positions[panel][0], positions[panel][1])
                require(Rect2(Vector2.ZERO, Vector2(root.size)).has_point(point), "Panel switch is offscreen")
        require(same_composition(before_resize, host.get_track_viewer_state()), "Resize changed viewer document")
        require(host.get_simulation_ticks() == clock, "Resize advanced gameplay physics")
    root.size = Vector2i(1280, 720)
    await frames(4)
    var camera: Camera3D = host.get_node("Presentation/Camera")
    var center: Vector2 = camera.unproject_position(source_vector(initial.vehicles[0].position))
    button(center, MOUSE_BUTTON_LEFT, true)
    motion(center + Vector2(65, 0))
    button(center + Vector2(65, 0), MOUSE_BUTTON_LEFT, false)
    await frames()
    var moved: Dictionary = host.get_track_viewer_state()
    require(initial.vehicles[0].position != moved.vehicles[0].position, "Mouse picking/dragging did not move the vehicle")
    action({"op":"undo"})
    require(host.get_track_viewer_state().vehicles[0].position == initial.vehicles[0].position, "Drag undo failed")
    action({"op":"duplicate"})
    var duplicate: Dictionary = host.get_track_viewer_state()
    require(duplicate.vehicles.size() == 2, "Vehicle duplication failed")
    action({"op":"edit", "damage":[0.7, 0.4, 0.2, 0.1], "angles":[35, 12, -8]})
    var damaged: Dictionary = host.get_track_viewer_state()
    require(damaged.geometry_hashes[0] == duplicate.geometry_hashes[0], "Damage leaked to another vehicle")
    require(damaged.geometry_hashes[1] != duplicate.geometry_hashes[1], "Damage did not deform the preview")
    require(damaged.paint_hashes[1] != duplicate.paint_hashes[1], "Damage did not alter the paint")
    action({"op":"edit", "weapons":["Machine Gun", "", ""]})
    # Resource-backed catalogs include all original models; exercise another model too.
    if initial.models.size() > 1:
        action({"op":"add", "model":initial.models[0] if initial.models[0].to_upper() != initial.vehicles[0].model.to_upper() else initial.models[1]})
    var timed: Dictionary = host.get_track_viewer_state()
    timed.seconds = 12.3456789012
    timed.quality.shadows = 2
    timed.quality.local_lights = 2
    timed.quality.fog = 2
    timed.quality.glow = 2
    timed.quality.shafts = 2
    action({"op":"restore", "document":timed})
    action({"op":"save", "name":"Roundtrip"})
    var saved: Dictionary = host.get_track_viewer_state()
    action({"op":"delete"})
    action({"op":"load", "name":"Roundtrip"})
    require(same_composition(saved, host.get_track_viewer_state()), "Saved layout roundtrip changed composition")
    require(host.get_track_viewer_state().quality == saved.quality, "Saved rendering quality changed")
    var invalid: Dictionary = saved.duplicate(true)
    invalid["track"] = "missing_track"
    require(not host.track_viewer_action({"op":"restore", "document":invalid}), "Invalid layout was accepted")
    require(same_composition(saved, host.get_track_viewer_state()), "Failed load destroyed the document")
    invalid = saved.duplicate(true)
    invalid.vehicles[0].tire_quality = "missing_quality"
    require(not host.track_viewer_action({"op":"restore", "document":invalid}), "Missing appearance resource was accepted")
    require(same_composition(saved, host.get_track_viewer_state()), "Appearance load failure destroyed the document")
    for pipeline in [true, false, true, false]:
        action({"op":"pipeline", "enhanced":pipeline})
        await frames(3)
        require(same_composition(saved, host.get_track_viewer_state()), "Pipeline switch changed composition")
    var screen := Vector2(640, 360)
    button(screen, MOUSE_BUTTON_RIGHT, true)
    await frames(1)
    motion(screen, Vector2(1, 0))
    await frames(1)
    motion(screen, Vector2(10, -5))
    await frames(1)
    key(KEY_W, true)
    await frames(5)
    key(KEY_W, false)
    button(screen, MOUSE_BUTTON_RIGHT, false)
    await frames(2)
    var flown: Dictionary = host.get_track_viewer_state()
    require(flown.eye != saved.eye and flown.yaw != saved.yaw, "Free camera failed")
    require(not flown.flying and Input.mouse_mode == Input.MOUSE_MODE_VISIBLE, "Free camera did not release input")
    button(screen, MOUSE_BUTTON_RIGHT, true)
    await frames(1)
    key(KEY_W, true)
    host.notification(Node.NOTIFICATION_APPLICATION_FOCUS_OUT)
    await frames(2)
    var unfocused: Dictionary = host.get_track_viewer_state()
    require(not unfocused.flying and Input.mouse_mode == Input.MOUSE_MODE_VISIBLE, "Focus loss retained mouse capture")
    await frames(2)
    require(host.get_track_viewer_state().eye == unfocused.eye, "Focus loss retained movement keys")
    host.notification(Node.NOTIFICATION_APPLICATION_FOCUS_IN)
    action({"op":"restore", "document":saved})
    action({"op":"select", "index":0})
    await frames()
    # A dirty exit must stay in the viewer until the user chooses a modal action.
    action({"op":"edit", "angles":[10, 0, 0]})
    key(KEY_ESCAPE, true)
    key(KEY_ESCAPE, false)
    await frames(3)
    require(host.get_track_viewer_state().ui_positions.has("confirm_cancel"), "Dirty exit did not ask about unsaved changes")
    await click_ui("confirm_cancel")
    require(not host.get_track_viewer_state().is_empty(), "Cancel exited the viewer")
    action({"op":"restore", "document":saved})
    if DisplayServer.get_name() != "headless":
        await RenderingServer.frame_post_draw
        root.get_texture().get_image().save_png("res://trackviewer_ui.png")
        action({"op":"capture", "pair":true})
        for frame in 220:
            await process_frame
            if not host.get_track_viewer_state().capturing: break
        var captured: Dictionary = host.get_track_viewer_state()
        require(not captured.capturing and captured.status.begins_with("Saved matched"), "Comparison capture failed: " + str(captured.status))
        require(same_composition(saved, captured), "Capture moved the scene")
        require(not captured.hidden and not captured.enhanced, "Capture did not restore UI/pipeline")
        var folder: String = captured.capture_directory
        var original := Image.load_from_file(folder.path_join("original.png"))
        var enhanced := Image.load_from_file(folder.path_join("enhanced.png"))
        var comparison := Image.load_from_file(folder.path_join("comparison.png"))
        require(original != null and enhanced != null and comparison != null, "Missing capture images")
        if original and enhanced and comparison:
            require(original.get_size() == root.size and enhanced.get_size() == root.size, "Capture resolution changed")
            require(original.get_data() != enhanced.get_data(), "Original and Enhanced are identical")
            require(comparison.get_width() == root.size.x * 2, "Comparison dimensions are wrong")
        print("TRACKVIEW_CAPTURE_DIR=" + ProjectSettings.globalize_path(folder))
        action({"op":"pipeline", "enhanced":true})
        action({"op":"capture", "pair":false})
        for frame in 200:
            await process_frame
            if not host.get_track_viewer_state().capturing: break
        var single: Dictionary = host.get_track_viewer_state()
        require(single.status.begins_with("Saved ") and single.enhanced, "Single capture did not preserve Enhanced")
        require(FileAccess.file_exists(single.capture_directory.path_join("enhanced.png")), "Single PNG is missing")
        action({"op":"capture", "pair":true})
        key(KEY_ESCAPE, true)
        key(KEY_ESCAPE, false)
        await frames(3)
        var cancelled: Dictionary = host.get_track_viewer_state()
        require(not cancelled.capturing and cancelled.enhanced and not cancelled.hidden, "Cancelled capture did not restore state")
        action({"op":"capture", "pair":true})
        root.size += Vector2i(2, 0)
        await frames(4)
        var resized: Dictionary = host.get_track_viewer_state()
        require(not resized.capturing and resized.enhanced and not resized.hidden, "Resize failure did not restore state")
        root.size = Vector2i(1280, 720)
        await frames(3)
    action({"op":"track", "track":"City Assault"})
    require(host.get_track_viewer_state().vehicles.is_empty(), "Track switch retained stale vehicles")
    action({"op":"load", "name":"Roundtrip"})
    require(same_composition(saved, host.get_track_viewer_state()), "Cross-track restore changed layout")
    var baseline: Dictionary = {}
    for cycle in 4:
        action({"op":"exit"})
        await frames(5)
        require(host.get_track_viewer_state().is_empty() and host.get_frontend_screen() == "main_menu", "Exit did not return to main menu")
        var restored_graphics: Dictionary = host.get_graphics_state()
        for setting in ["pipeline", "shadows", "render_scale", "aa", "texture_filtering", "texture_quality"]:
            require(restored_graphics[setting] == entry_graphics[setting], "Viewer changed game graphics: " + setting)
        require(host.enter_track_viewer(), "Repeated viewer entry failed")
        await frames(5)
        var current: Dictionary = host.get_track_viewer_state()
        if cycle == 0: baseline = current
        else:
            require(current.entity_count == baseline.entity_count, "Viewer entities accumulated across entry")
            require(current.native_resources == baseline.native_resources, "Viewer native resources accumulated across entry")
    action({"op":"exit"})
    await frames(5)
    host.queue_free()
    await frames(8)
    await create_timer(0.15).timeout
    if not failed: print("ROADWARS_TRACKVIEWER_SMOKE_OK")
    quit(1 if failed else 0)
