"""Verify original frontend startup, screen rendering and host lifetime."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
from local_config import runtime_executable, game_directory
from stage_godot_validation import stage_project

ROOT = Path(__file__).resolve().parents[1]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headless', action='store_true')
    parser.add_argument('--driver', choices=('vulkan', 'metal', 'opengl3'))
    parser.add_argument('--project-dir', type=Path,
                        help='Optional staged Godot project for testing while the game is running')
    parser.add_argument('--responsive-ui', action='store_true', help='Check all frontend pages through repeated aspect-ratio changes')
    parser.add_argument('--races', action='store_true', help='Check live Single/Quick menu launches, Loading and BGM')
    parser.add_argument('--style', action='store_true', help='Check native notice style, Track/Summary fonts and icon transitions')
    parser.add_argument('--season', action='store_true', help='Check Season profile creation, Garage, race launch, reload and deletion')
    parser.add_argument('--season-load', metavar='NAME', help='Read an existing Season with native Enter without changing its save')
    parser.add_argument('--garage-ui', action='store_true', help='Capture and check actual Garage stores, rows and confirmations at two resolutions')
    parser.add_argument('--attract', action='store_true', help='Check Title idle demo, black transitions and return')
    parser.add_argument('--replay', action='store_true', help='Check real Replay controls and live-state restoration with a diagnostic recorder')
    parser.add_argument('--default-config', action='store_true', help='Exercise the no-game-dir host config path')
    args = parser.parse_args()
    if args.project_dir is None:
        args.project_dir = ROOT / 'platform/godot/project'
        if args.responsive_ui or args.season or args.season_load or args.style:
            label = 'responsive' if args.responsive_ui else 'style' if args.style else 'season_load' if args.season_load else 'season'
            name = ('RoadWars Responsive UI Test' if args.responsive_ui else 'RoadWars Existing Season Read Test' if args.season_load
                    else 'RoadWars Frontend Style Test' if args.style else 'RoadWars Season Smoke Test')
            args.project_dir = stage_project(args.project_dir,
                                            ROOT / 'build/frontend_validation' / label, name)
    config = json.loads((ROOT / 'config.local.json').read_text())
    capture_dir = ROOT / 'build' / 'frontend_captures'
    capture_dir.mkdir(parents=True, exist_ok=True)
    script = 'responsive_ui_smoke_test' if args.responsive_ui else 'frontend_style_smoke_test' if args.style else 'season_menu_smoke_test' if args.season or args.season_load else 'garage_ui_smoke_test' if args.garage_ui else 'replay_smoke_test' if args.replay else 'title_attract_smoke_test' if args.attract else 'race_menu_smoke_test' if args.races else 'menu_smoke_test'
    if not (args.project_dir / 'project.godot').is_file():
        raise ValueError('Validation project must contain project.godot')
    command = [str(runtime_executable()), '--audio-driver', 'Dummy', '--path', str(args.project_dir.resolve()),
               '--script', 'res://' + script + '.gd']
    if args.driver:
        command += ['--rendering-driver', args.driver, '--rendering-method',
                    'gl_compatibility' if args.driver == 'opengl3' else 'forward_plus']
    if args.headless:
        command.append('--headless')
    command += ['--', '--no-debug-overlay', '--capture-dir=' + str(capture_dir)]
    if args.season_load:
        command.append('--load-existing-season=' + args.season_load)
    if args.replay:
        command += ['--race', '--race-ai=1', '--race-replay-seconds=30',
                    '--capture=' + str(capture_dir / 'replay.png')]
    if args.default_config:
        command.append('--debug')
    if not args.default_config:
        command += ['--game-dir=' + str(game_directory())]
    options = {}
    if os.name == 'nt':
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        options['startupinfo'] = startup
    if not (args.project_dir / '.godot/global_script_class_cache.cfg').is_file():
        imported = subprocess.run([config['godot_executable'], '--audio-driver', 'Dummy',
                                   '--headless', '--editor', '--import', '--quit', '--path',
                                   str(args.project_dir.resolve())], cwd=ROOT, capture_output=True,
                                  text=True, timeout=120, **options)
        if imported.returncode:
            print(imported.stdout + imported.stderr)
            return 1
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=300 if args.responsive_ui else 240 if args.season else 120, **options)
    output = result.stdout + '\n' + result.stderr
    log_name = 'frontend_smoke_headless.log' if args.headless else 'frontend_smoke.log'
    if args.responsive_ui:
        log_name = 'responsive_ui_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.attract:
        log_name = 'title_attract_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.replay:
        log_name = 'replay_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.garage_ui:
        log_name = 'garage_ui_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.season:
        log_name = 'season_menu_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.season_load:
        log_name = 'season_load_smoke' + ('_headless' if args.headless else '') + '.log'
    if args.style:
        log_name = 'frontend_style_smoke' + ('_headless' if args.headless else '') + '.log'
    (ROOT / 'build' / log_name).write_text(output, encoding='utf-8')
    print(output)
    marker = 'ROADWARS_SEASON_MENU_SMOKE_OK' if args.season else 'ROADWARS_GARAGE_UI_SMOKE_OK' if args.garage_ui else 'ROADWARS_REPLAY_SMOKE_OK' if args.replay else 'ROADWARS_TITLE_ATTRACT_SMOKE_OK' if args.attract else 'ROADWARS_RACE_MENU_SMOKE_OK' if args.races else 'ROADWARS_MENU_SMOKE_OK'
    if args.responsive_ui:
        marker = 'ROADWARS_RESPONSIVE_UI_SMOKE_OK'
    if args.season_load:
        marker = 'ROADWARS_SEASON_LOAD_SMOKE_OK'
    if args.style:
        marker = 'ROADWARS_FRONTEND_STYLE_SMOKE_OK'
    driver_mismatch = (not args.headless and args.driver is not None and
                       ((args.driver == 'vulkan' and 'Vulkan ' not in output) or
                        (args.driver == 'opengl3' and ('OpenGL API' not in output or 'ANGLE' in output))))
    if (result.returncode or 'ERROR:' in output or 'leaked' in output.lower() or marker not in output
            or driver_mismatch):
        return 1
    if not args.headless:
        print('Frontend captures:', capture_dir)
    return 0

if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
