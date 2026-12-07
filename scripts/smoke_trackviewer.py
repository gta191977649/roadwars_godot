"""Validate the host-only Trackviewer with isolated user data and silent audio."""
import argparse
from pathlib import Path
import subprocess
import shutil
from local_config import ROOT, game_directory, load_config
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--headless", action="store_true")
    parser.add_argument("--from-menu", action="store_true")
    parser.add_argument("--render-parity", action="store_true",
                        help="Compare race/viewer sun projection and exercise live effects")
    args = parser.parse_args()
    label = "menu" if args.from_menu else "race"
    label += "-headless" if args.headless else "-vulkan"
    if args.render_parity:
        label = "render-parity" + ("-headless" if args.headless else "-vulkan")
    project = stage_project(ROOT / "platform/godot/project",
                            ROOT / "build/trackviewer" / label,
                            "RoadWars Trackviewer Validation " + label)
    # Validate the current build even when an interactive editor holds the development DLL.
    native = ROOT / "build/artifacts/godot/roadwars_godot.dll"
    if native.is_file():
        shutil.copy2(native, project / "bin/roadwars_godot.dll")
    shutil.copytree(ROOT / "platform/godot/project/.godot/imported",
                    project / ".godot/imported", dirs_exist_ok=True)
    settings = project / "project.godot"
    settings.write_text(settings.read_text(encoding="utf-8").replace(
        "[rendering]", "[rendering]\nshader_compiler/shader_cache/enabled=false"),
        encoding="utf-8")
    engine = Path(load_config()["godot_executable"])
    console = engine.with_name(engine.stem + "_console.exe")
    if console.is_file():
        engine = console
    command = [str(engine), "--audio-driver", "Dummy", "--path", str(project),
               "--script", "res://" + ("track_viewer_render_test.gd" if args.render_parity
                                       else "track_viewer_smoke_test.gd")]
    if args.headless:
        command.append("--headless")
    command += ["--", "--game-dir=" + str(game_directory())]
    if args.render_parity:
        command += ["--race", "--race-ai=1", "--race-seed=31",
                    "--race-track=Venom Beach", "--race-vehicle=Animal"]
    elif args.from_menu:
        command += ["--frontend-screen=main_menu"]
    else:
        command += ["--race-track=Dark Forest", "--race-vehicle=Animal"]
    result = subprocess.run(command, capture_output=True, text=True, timeout=240, cwd=ROOT)
    log = result.stdout + "\n" + result.stderr
    (project / "validation.log").write_text(log, encoding="utf-8")
    print(log)
    marker = "ROADWARS_TRACKVIEWER_RENDER_OK" if args.render_parity else "ROADWARS_TRACKVIEWER_SMOKE_OK"
    return int(result.returncode != 0 or marker not in log or
               "ERROR:" in log or "leaked" in log.lower())


if __name__ == "__main__":
    raise SystemExit(main())
