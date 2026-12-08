"""Audit native 1440p Balanced six-car combat against a 120 FPS frame budget."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from local_config import ROOT, game_directory, load_config, resolve_track, runtime_executable
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tracks', nargs='+')
    parser.add_argument('--frames', type=int, default=1800)
    parser.add_argument('--seconds', type=float, default=30)
    parser.add_argument('--fps-limit', type=int, default=120)
    parser.add_argument('--label', default='b390-2k120')
    parser.add_argument('--config', choices=('Debug','Release'), default='Release')
    parser.add_argument('--enforce', action='store_true', help='Fail if any 1%% low is below 120 FPS')
    args = parser.parse_args()
    if args.frames < 300 or args.frames > 12000:
        parser.error('Use 300..12000 measured frames')
    if not 1 <= args.seconds <= 120 or args.fps_limit < 0:
        parser.error('Use 1..120 seconds and a nonnegative frame limit')
    if not args.label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-' for c in args.label):
        parser.error('Use an alphanumeric label')
    destination = ROOT / 'build/frame-budget' / args.label
    project = stage_project(ROOT / 'platform/godot/project', destination / 'project',
                            'RoadWars Frame Budget ' + args.label)
    artifact = ROOT / 'build/artifacts' / ('godot-release' if args.config == 'Release' else 'godot') / 'roadwars_godot.dll'
    if not artifact.is_file():
        raise ValueError('Build the requested Godot configuration before profiling')
    shutil.copy2(artifact,project / 'bin/roadwars_godot.dll')
    binary_hash = hashlib.sha256(artifact.read_bytes()).hexdigest()
    imported = ROOT / 'platform/godot/project/.godot/imported'
    if imported.is_dir(): shutil.copytree(imported, project / '.godot/imported', dirs_exist_ok=True)
    editor = Path(load_config()['godot_executable'])
    console = editor.with_name(editor.stem + '_console.exe')
    if console.is_file(): editor = console
    with (destination / 'import.log').open('w') as stream:
        result = subprocess.run([str(editor), '--headless', '--audio-driver', 'Dummy', '--path',
            str(project), '--editor', '--import', '--quit'], stdout=stream, stderr=subprocess.STDOUT, timeout=120)
    if result.returncode or 'ERROR:' in (destination / 'import.log').read_text():
        raise RuntimeError('Import failed')
    tracks = [resolve_track(name) for name in args.tracks] if args.tracks else sorted(
        item.name for item in (game_directory() / 'Tracks').iterdir() if (item / 'World').is_dir())
    summaries = {}
    for track in tracks:
        output = destination / track.lower().replace(' ', '-')
        with output.with_suffix('.log').open('w') as stream:
            result = subprocess.run([str(runtime_executable()), '--audio-driver', 'Dummy',
                '--path', str(project), '--rendering-method', 'forward_plus', '--script',
                'res://frame_budget_test.gd', '--', '--game-dir=' + str(game_directory()),
                '--no-debug-overlay', '--vfx-profile', '--race', '--race-track=' + track,
                '--race-vehicle=Animal', '--race-ai=5', '--race-seed=1', '--race-laps=10',
                '--budget-frames=' + str(args.frames), '--budget-output=' + str(output),
                '--budget-seconds=' + str(args.seconds), '--budget-fps=' + str(args.fps_limit)],
                # Match live 60 Hz simulation work to elapsed time, not draw count.
                stdout=stream, stderr=subprocess.STDOUT, timeout=180)
        log = output.with_suffix('.log').read_text()
        if result.returncode or 'ERROR:' in log or 'leaked' in log.lower() or 'ROADWARS_FRAME_BUDGET_OK' not in log:
            raise RuntimeError(track + ': ' + log[-4000:])
        data = json.loads(output.with_suffix('.json').read_text())
        data['configuration'] = args.config
        data['dll_sha256'] = binary_hash
        data['passed'] = data['one_percent_low_fps'] >= 120 and data['gpu_p99_ms'] <= 1000/120
        summaries[track] = data
        print(f"{track}: GPU p99 {data['gpu_p99_ms']:.2f} ms; "
              f"frame p99 {data['frame_p99_ms']:.2f} ms; "
              f"1% low {data['one_percent_low_fps']:.1f} FPS; "
              f"over budget {data['frames_over_budget']}/{data['frames']}", flush=True)
        (destination / 'summary.json').write_text(json.dumps(summaries, indent=2))
    if args.enforce and any(not data['passed'] for data in summaries.values()):
        raise RuntimeError('Some tracks missed the 120 FPS budget; see summary.json')


if __name__ == '__main__':
    main()
