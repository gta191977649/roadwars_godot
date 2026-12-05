extends SceneTree

# Verify that the exported EXE can launch the existing GPU backend probe itself.
func _initialize() -> void:
    call_deferred("run_test")

func run_test() -> void:
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    print("BACKEND_PROBE_CONTEXT res=", ProjectSettings.globalize_path("res://"), " exe=", OS.get_executable_path(), " user=", OS.get_user_data_dir())
    var active: int = host.get_graphics_state().active_backend
    var target := 5 if active == 1 else 1
    if not host.graphics_test_apply({"backend": target}, true):
        push_error("Exported graphics backend probe failed: " + str(host.get_graphics_state()))
        quit(1)
        return
    if not host.get_graphics_state().restart_required:
        push_error("Backend change did not request a restart")
        quit(1)
        return
    if not host.graphics_test_apply({"backend": active}, true) or host.get_graphics_state().restart_required:
        push_error("Cannot restore the active graphics backend")
        quit(1)
        return
    root.remove_child(host)
    host.free()
    print("ROADWARS_GRAPHICS_BACKENDS_OK")
    quit(0)
