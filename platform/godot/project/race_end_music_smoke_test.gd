extends SceneTree

func _initialize() -> void:
    call_deferred("run_test")

func require(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func run_test() -> void:
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    var racing_duration := 1857152.0 / 22050.0
    var terminal := false
    for frame in range(3600):
        if not require(host.competition_test_step(0.25, true), "Music race simulation failed"):
            return
        var state: Dictionary = host.get_competition_state()
        if state.get("terminal", false):
            if not require(not state.get("eliminated", false), "Music test ended by elimination instead of crossing the finish"):
                return
            terminal = true
            break
        if state.get("phase", "") == "racing":
            if not require(abs(host.get_race_music_duration() - racing_duration) < 0.00001,
                           "Race changed music before player terminal"):
                return
        if frame % 60 == 0:
            await process_frame
    if not require(terminal, "Autopilot did not reach a real race ending"):
        return
    if not require(host.is_race_music_playing() and host.has_node("OriginalRaceMusic") and
                   abs(host.get_race_music_duration() - racing_duration) > 0.01 and
                   abs(host.get_race_music_gain() - 26213.0 / 32767.0) < 0.00001,
                   "Terminal race did not switch to ending music at MUSIC volume"):
        return
    var voice = host.get_node("OriginalRaceMusic")
    var peak := -200.0
    var deadline := Time.get_ticks_msec() + 400
    while Time.get_ticks_msec() < deadline:
        if not require(host.competition_test_step(1.0 / 60, true), "Terminal music step failed"):
            return
        await process_frame
        peak = maxf(peak, AudioServer.get_bus_peak_volume_left_db(0, 0))
    if not require(host.get_node("OriginalRaceMusic") == voice and
                   host.get_race_music_position() > 0.1, "Ending music restarted each update"):
        return
    if DisplayServer.get_name() != "headless" and not require(peak > -70, "Ending music mixer is silent"):
        return
    host.seek_race_music_for_test(host.get_race_music_duration() - 0.15)
    await create_timer(0.6).timeout
    if not require(host.is_race_music_playing() and host.get_race_music_position() < 2,
                   "Ending music failed to loop"):
        return
    host.restart_smoke_scene()
    host.set_process(false)
    if not require(abs(host.get_race_music_duration() - racing_duration) < 0.00001,
                   "Restart retained ending music"):
        return
    root.remove_child(host)
    host.free()
    await process_frame
    print("ROADWARS_END_MUSIC_SMOKE_OK: real terminal; MUSIC gain; continuity; loop; restart; teardown")
    quit(0)
