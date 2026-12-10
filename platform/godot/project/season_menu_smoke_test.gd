extends SceneTree

var host
var failed := false
var profile_name := ""
var unlocks_existed := false
var original_unlocks := PackedByteArray()
var existing_save_path := ""
var save_directory := ""
var existing_save_existed := false
var existing_save_backup := PackedByteArray()

func _initialize() -> void:
    if ProjectSettings.get_setting("application/config/name", "") == "RoadWars Reconstruction":
        push_error("Season acceptance requires an isolated validation project/user directory")
        quit(1)
        return
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--game-dir="):
            save_directory = argument.trim_prefix("--game-dir=").path_join("Saved Seasons")
    if save_directory.is_empty():
        push_error("Season acceptance requires an explicit installation directory")
        quit(1)
        return
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--load-existing-season="):
            var name := argument.trim_prefix("--load-existing-season=")
            if not name.contains("/") and not name.contains("\\"):
                existing_save_path = save_directory.path_join(name + ".pse")
                existing_save_existed = FileAccess.file_exists(existing_save_path)
                if existing_save_existed:
                    existing_save_backup = FileAccess.get_file_as_bytes(existing_save_path)
    unlocks_existed = FileAccess.file_exists("user://Saved Seasons/unlocks.dat")
    if unlocks_existed:
        original_unlocks = FileAccess.get_file_as_bytes("user://Saved Seasons/unlocks.dat")
    call_deferred("run_test")

func restore_unlocks() -> bool:
    if not existing_save_path.is_empty():
        if existing_save_existed and FileAccess.get_file_as_bytes(existing_save_path) != existing_save_backup:
            var original_file := FileAccess.open(existing_save_path, FileAccess.WRITE)
            if original_file == null:
                return false
            original_file.store_buffer(existing_save_backup)
            original_file.close()
        elif not existing_save_existed and FileAccess.file_exists(existing_save_path):
            if DirAccess.remove_absolute(existing_save_path) != OK:
                return false
    var path := "user://Saved Seasons/unlocks.dat"
    if not unlocks_existed:
        if FileAccess.file_exists(path):
            return DirAccess.remove_absolute(path) == OK
        return true
    var file := FileAccess.open(path, FileAccess.WRITE)
    if file == null:
        return false
    file.store_buffer(original_unlocks)
    file.close()
    return true

func require(value: bool, message: String) -> bool:
    if not value:
        failed = true
        var test_path := save_directory.path_join(profile_name + ".pse")
        if profile_name.begins_with("CWTEST") and FileAccess.file_exists(test_path):
            DirAccess.remove_absolute(test_path)
        restore_unlocks()
        push_error(message)
        quit(1)
    return value

func step(command: String = "", elapsed: float = 0.31) -> bool:
    if not require(host.frontend_test_step(0.0, "") and
                   host.frontend_test_step(elapsed, command), "Season input failed: " + command):
        return false
    await process_frame
    return true

func capture(name: String) -> void:
    if DisplayServer.get_name() == "headless":
        return
    if host.get_frontend_screen() != "loading":
        host.frontend_test_step(0.31, "")
    await RenderingServer.frame_post_draw
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-dir="):
            require(root.get_texture().get_image().save_png(
                argument.trim_prefix("--capture-dir=").path_join("season_" + name + ".png")) == OK,
                "Season capture failed")

func wait_loading(target: String) -> bool:
    var progress := -1.0
    for frame in range(260):
        var state: Dictionary = host.get_competition_state()
        if host.get_frontend_screen() != "loading":
            return require(host.get_frontend_screen() == target or
                           state.get("phase", "") == target, "Wrong Season loading destination")
        var value: float = state.get("loading_progress", -1.0)
        if not require(value >= progress and value >= 0.0 and value <= 1.0,
                       "Season loading progress invalid"):
            return false
        progress = value
        if not require(host.frontend_test_step(0.05, ""), "Season resource preparation failed"):
            return false
        await process_frame
    return require(false, "Season loading timeout")

func key(code: Key, unicode: int = 0) -> void:
    var event := InputEventKey.new()
    event.keycode = code
    event.physical_keycode = code
    event.unicode = unicode
    event.pressed = true
    root.push_input(event)
    event = InputEventKey.new()
    event.keycode = code
    event.physical_keycode = code
    event.pressed = false
    root.push_input(event)
    for frame in range(3):
        await process_frame

func open_season() -> bool:
    return await step("right") and await step("right") and await step("accept") and require(
        host.get_frontend_screen() == "season_type", "Season type page missing")

func exit_partial_race() -> bool:
    host.set_process(true)
    await key(KEY_ESCAPE)
    if not require(host.get_competition_state().get("pause_menu", false), "Season pause missing"):
        return false
    # The original No Replay menu has Continue, Quit Race, Exit to Main, Exit Game.
    await key(KEY_DOWN)
    await key(KEY_DOWN)
    await key(KEY_ENTER)
    host.set_process(false)
    return require(host.get_frontend_screen() == "main_menu", "Season pause exit failed")

func quit_season_race() -> bool:
    host.set_process(true)
    await key(KEY_ESCAPE)
    if not require(host.get_competition_state().get("pause_menu", false), "Season quit pause missing"):
        return false
    await key(KEY_DOWN)
    await key(KEY_ENTER)
    host.set_process(false)
    return require(host.get_frontend_screen() == "race_results", "Season Quit did not show results")

func run_test() -> void:
    root.size = Vector2i(960, 540)
    var profile_base := "CWTEST" + str(int(Time.get_unix_time_from_system() * 1000))
    profile_name = profile_base + " x"
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    for page in range(6):
        if host.get_frontend_screen() == "main_menu":
            break
        if not await step("accept"):
            return
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--load-existing-season="):
            profile_name = argument.trim_prefix("--load-existing-season=")
            if not await open_season() or not await step("right") or not await step("accept"):
                return
            if not require(host.frontend_test_select_option(profile_name), "Existing profile is missing"):
                return
            host.set_process(true)
            await key(KEY_ENTER)
            await create_timer(0.6).timeout
            host.set_process(false)
            var loaded: Dictionary = host.get_competition_state()
            if not require(loaded.get("season_active", false) and
                           loaded.get("season_name", "") == profile_name and
                           host.get_frontend_screen() in ["select_league", "start_race_summary"],
                           "Native Enter failed to restore existing Season: " + host.get_frontend_action()):
                return
            await capture("existing_loaded")
            print("Existing Season loaded: ", profile_name, " page=", host.get_frontend_screen(),
                  " progress=", loaded.get("season_completed_races"), "/", loaded.get("season_total_races"),
                  " cash=", loaded.get("season_cash"))
            host.queue_free()
            await process_frame
            await create_timer(0.1).timeout
            if not require(restore_unlocks(), "Cannot restore pre-test unlock data"):
                return
            print("ROADWARS_SEASON_LOAD_SMOKE_OK: existing profile, native Enter, read-only save")
            quit(0)
            return
    if not await open_season() or not await step("accept"):
        return
    if not require(host.get_frontend_screen() == "create_season" and
                   host.frontend_test_select_option("new_season"), "Editable season row missing"):
        return
    host.set_process(true)
    await key(KEY_TAB)
    await key(KEY_BACKSPACE)
    host.set_process(false)
    if not await step("text:" + profile_base):
        return
    host.set_process(true)
    await key(KEY_SPACE, 32)
    await key(KEY_X, 120)
    host.set_process(false)
    if not require(host.get_frontend_screen() == "create_season", "Typing a space accepted the Season name"):
        return
    await capture("create_name")
    if not await step("accept") or not require(host.get_frontend_screen() == "select_character",
                                              "New Season character page missing"):
        return
    if not await step("accept") or not require(host.get_frontend_screen() == "select_league",
                                              "New Season league page missing"):
        return
    await capture("league")
    if not await step("accept") or not require(host.get_frontend_screen() == "start_race_summary",
                                              "Season summary missing"):
        return
    var saved_path := save_directory.path_join(profile_name + ".pse")
    if not require(FileAccess.file_exists(saved_path) and
                   FileAccess.get_file_as_bytes(saved_path).size() == 70556,
                   "Season was not saved in the original installation directory"):
        return
    var initial: Dictionary = host.get_competition_state()
    if not require(initial.get("season_name", "") == profile_name and
                   initial.get("season_completed_races", -1) == 0 and
                   initial.get("season_total_races", 0) == 8, "Initial Season profile incorrect"):
        return
    var initial_cash: int = initial.get("season_cash", -1)
    if not require(initial_cash >= 0 and initial_cash <= 25000, "League entry cash invalid"):
        return
    await capture("summary")
    if not await step("accept") or not await wait_loading("modify_vehicle"):
        return
    if not require(host.get_competition_state().get("garage_cash", -1) == initial_cash,
                   "Garage discarded Season cash"):
        return
    for row in range(5):
        if not await step("down"):
            return
    if not await step("accept") or not await step("right") or not await step("", 1.0) or not await step("down") or not await step("accept"):
        return
    var paint: int = host.get_competition_state().get("garage_paint", -1)
    if not require(paint > 0, "Season Garage paint did not commit"):
        return
    await capture("garage_paint")
    if not await step("back") or not await step("back") or not require(
        host.get_frontend_screen() == "start_race_summary", "Season Garage back failed"):
        return
    if not await step("right") or not await step("accept"):
        return
    await capture("loading")
    if not await wait_loading("countdown"):
        return
    var race: Dictionary = host.get_competition_state()
    var loadouts: Array = race.get("loadouts", [])
    if not require(loadouts.size() == 6 and race.get("participants", 0) == 6 and
                   loadouts[5].get("paint", -1) == paint, "Season fixed roster or player paint missing"):
        return
    if not require(host.competition_test_step(0.5, false), "Season first race step failed"):
        return
    await capture("grid")
    if not await exit_partial_race() or not await open_season() or not await step("right") or not await step("accept"):
        return
    if not require(host.get_frontend_screen() == "load_season" and
                   host.frontend_test_select_option(profile_name), "Saved Season name missing"):
        return
    await capture("load_list")
    if not await step("accept") or not require(host.get_frontend_screen() == "start_race_summary",
                                              "Season reload summary missing"):
        return
    var loaded: Dictionary = host.get_competition_state()
    if not require(loaded.get("season_completed_races", -1) == 0 and
                   loaded.get("season_cash", -1) == initial_cash and
                   loaded.get("garage_paint", -1) == paint, "Season reload changed progress/cash/paint"):
        return
    await capture("reloaded_summary")
    # Real Quit Race actions settle DNF results; no ranking/points/cash is injected.
    for race_index in range(8):
        if not await step("right") or not await step("accept") or not await wait_loading("countdown"):
            return
        var current: Dictionary = host.get_competition_state()
        if not require(current.get("season_completed_races", -1) == race_index and
                       current.get("participants", 0) == 6 and
                       current.get("reverse", false) == (race_index >= 4),
                       "Season schedule direction/progress/grid changed"):
            return
        if not require(host.competition_test_step(0.5, false), "Season race presentation step failed"):
            return
        if race_index == 4:
            await capture("reverse_grid")
        if not await quit_season_race():
            return
        var settled: Dictionary = host.get_competition_state()
        if not require(settled.get("season_completed_races", -1) == race_index + 1,
                       "Quit Race did not persist one result"):
            return
        if race_index == 0:
            await capture("race_results")
        if not await step("accept") or not require(host.get_frontend_screen() ==
            ("season_results" if race_index == 7 else "standings"), "Season standings destination wrong"):
            return
        if race_index == 0:
            await capture("standings")
        if race_index == 7:
            await capture("season_results")
        if not await step("accept") or not require(host.get_frontend_screen() ==
            ("select_league" if race_index == 7 else "start_race_summary"), "Season next race/league failed"):
            return
    var final_cash: int = host.get_competition_state().get("season_cash", -1)
    if not require(final_cash >= initial_cash + 8 * 5000 + 40000,
                   "Season DNF stipends or league payout missing"):
        return
    if not await step("back") or not await step("left") or not await step("accept") or not require(
        host.get_frontend_screen() == "main_menu", "Season end confirmation failed"):
        return
    if not await open_season() or not await step("right") or not await step("accept") or not require(
        host.frontend_test_select_option(profile_name), "Completed Season profile missing"):
        return
    if not await step("accept") or not require(host.get_frontend_screen() == "select_league" and
        host.get_competition_state().get("season_cash", -1) == final_cash,
        "Completed Season reload compounded or omitted league award"):
        return
    if not await step("back") or not await step("left") or not await step("accept"):
        return
    # Remove only the profile created by this test through its real confirmation.
    if not await open_season() or not await step("accept") or not require(
        host.frontend_test_select_option(profile_name), "Test profile missing from Create list"):
        return
    if not await step("delete"):
        return
    await capture("delete_confirmation")
    if not await step("left") or not await step("accept") or not require(
        not host.frontend_test_select_option(profile_name), "Test profile deletion failed"):
        return
    if not require(not FileAccess.file_exists(saved_path),
                   "Season deletion did not remove the installation save"):
        return
    host.queue_free()
    await process_frame
    await create_timer(0.1).timeout
    if not require(restore_unlocks(), "Cannot restore pre-test unlock data"):
        return
    if not failed:
        print("ROADWARS_SEASON_MENU_SMOKE_OK: name/league/Garage/fixed roster/8 DNF results/reverse/reload/awards/delete")
        quit(0)
