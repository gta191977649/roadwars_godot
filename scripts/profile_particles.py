"""Measure native smoke overdraw and ground-fog GPU cost at 1080p, without audio."""
import argparse
import re
from pathlib import Path
import shutil
import subprocess

from local_config import ROOT, game_directory, load_config
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--label', required=True)
    parser.add_argument('--reuse-project', action='store_true',
                        help='Keep an existing staged binary for before/after comparisons')
    parser.add_argument('--resolution', default='1920x1080')
    parser.add_argument('--preset', type=int, choices=range(3), default=2)
    args = parser.parse_args()
    if not re.fullmatch(r'[1-9][0-9]{2,3}x[1-9][0-9]{2,3}', args.resolution):
        parser.error('Use a resolution such as 2560x1440')
    if not re.fullmatch(r'[a-zA-Z0-9_-]+', args.label):
        parser.error('Use an alphanumeric label')
    destination = ROOT / 'build/particle-performance' / args.label
    project = destination / 'project'
    if args.reuse_project:
        if not (project / 'project.godot').is_file():
            raise ValueError('No staged project exists for this label')
        shutil.copy2(ROOT / 'platform/godot/project/particle_performance_test.gd', project)
    else:
        project = stage_project(ROOT / 'platform/godot/project', project,
                                'RoadWars Particle Performance ' + args.label)
    imported = ROOT / 'platform/godot/project/.godot/imported'
    if imported.is_dir():
        shutil.copytree(imported, project / '.godot/imported', dirs_exist_ok=True)
    output = destination / 'captures'
    output.mkdir(exist_ok=True)
    editor = Path(load_config()['godot_executable'])
    console = editor.with_name(editor.stem + '_console.exe')
    if console.is_file():
        editor = console
    command = [str(editor), '--audio-driver', 'Dummy', '--path', str(project)]
    result = subprocess.run(command + ['--headless', '--editor', '--import', '--quit'],
                            capture_output=True, text=True, timeout=120)
    log = result.stdout + result.stderr
    (destination / 'import.log').write_text(log, encoding='utf-8')
    if result.returncode or 'ERROR:' in log:
        raise RuntimeError(log[-4000:])
    with (destination / 'run.log').open('w', encoding='utf-8') as stream:
        result = subprocess.run(command + ['--rendering-method', 'forward_plus',
            '--script', 'res://particle_performance_test.gd', '--',
            '--game-dir=' + str(game_directory()), '--no-debug-overlay', '--vfx-profile',
            '--race', '--race-track=Dark Forest', '--race-vehicle=Animal', '--race-ai=2',
            '--race-seed=31', '--particle-resolution=' + args.resolution,
            '--particle-preset=' + str(args.preset), str(output)],
            stdout=stream, stderr=subprocess.STDOUT, timeout=240)
    log = (destination / 'run.log').read_text(encoding='utf-8')
    if result.returncode or 'ERROR:' in log or 'leaked' in log.lower() or 'ROADWARS_PARTICLE_PERFORMANCE_OK' not in log:
        raise RuntimeError(log[-5000:])
    print(log)


if __name__ == '__main__':
    main()
