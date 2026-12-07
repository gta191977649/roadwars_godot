"""Check native UI batching, stable synchronization and resource teardown silently."""
import argparse
import json
from pathlib import Path
import subprocess

from local_config import ROOT, game_directory, load_config
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--driver', choices=['vulkan', 'opengl3'], default='vulkan')
    args = parser.parse_args()
    destination = ROOT / 'build/ui_efficiency' / args.driver
    project = stage_project(ROOT / 'platform/godot/project', destination / 'project',
                            'RoadWars UI Efficiency ' + args.driver)
    output = destination / 'metrics.json'
    command = [load_config()['godot_executable'], '--audio-driver', 'Dummy',
               '--rendering-driver', args.driver, '--rendering-method',
               'gl_compatibility' if args.driver == 'opengl3' else 'forward_plus',
               '--path', str(project), '--script', 'res://ui_efficiency_test.gd', '--',
               '--no-debug-overlay', '--game-dir=' + str(game_directory()),
               '--efficiency-output=' + str(output)]
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=60)
    text = result.stdout + result.stderr
    (destination / 'test.log').write_text(text, encoding='utf-8')
    print(text)
    if result.returncode or 'ROADWARS_UI_EFFICIENCY_OK' not in text or 'ERROR:' in text or 'leaked' in text:
        return 1
    metrics = json.loads(output.read_text())
    for screen, row in metrics.items():
        if row['ui_updates'] or row['scene_visits']:
            raise AssertionError('Static UI performed redundant synchronization: ' + screen)
        if row['distinct_materials'] >= row['visible_images'] or row['draw_calls_mean'] >= row['visible_images']:
            raise AssertionError('Native material sharing/batching regressed: ' + screen)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
