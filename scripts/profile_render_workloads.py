"""Run fixed-tick native rendering workloads; retain raw counters and memory peaks."""
import argparse
import ctypes
import json
import os
import hashlib
import shutil
from pathlib import Path
import statistics
import subprocess
import time

from local_config import ROOT, game_directory, load_config
from stage_godot_validation import stage_project


def process_memory(process):
    if os.name != 'nt':
        return {}
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [('cb', wintypes.DWORD), ('faults', wintypes.DWORD)] + [
            (name, ctypes.c_size_t) for name in
            ('peak_working', 'working', 'peak_paged', 'paged', 'peak_nonpaged',
             'nonpaged', 'pagefile', 'peak_pagefile', 'private')]

    counters = Counters()
    counters.cb = ctypes.sizeof(counters)
    query = ctypes.windll.psapi.GetProcessMemoryInfo
    query.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD]
    if not query(int(process._handle), ctypes.byref(counters), counters.cb):
        return {}
    return {'peak_working_set_bytes': counters.peak_working,
            'sampled_private_bytes': counters.private}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--label', required=True)
    parser.add_argument('--pipeline', choices=['original','enhanced'])
    parser.add_argument('--fixed-render-clock', action='store_true',
                        help='Use Godot fixed-fps for repeatable shader TIME comparisons')
    parser.add_argument('--reuse-project', action='store_true',
                        help='Keep an existing staged DLL for baseline remeasurement')
    parser.add_argument('--check-combat-reuse', action='store_true',
                        help='Fail if a combat workload creates renderer resources or audio voices')
    parser.add_argument('--scenario', choices=['no_overlay', 'weapons', 'replay', 'track_switch', 'mine_hit'],
                        action='append')
    args = parser.parse_args()
    if args.check_combat_reuse and args.scenario and not {'weapons', 'mine_hit'}.intersection(args.scenario):
        parser.error('--check-combat-reuse requires a combat scenario')
    if not args.label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-' for c in args.label):
        parser.error('Use an alphanumeric label')
    destination = ROOT / 'build/render_workloads' / args.label
    project = destination / 'project'
    if args.reuse_project:
        if not (project / 'bin/roadwars_godot.dll').is_file():
            raise ValueError('No staged baseline DLL to reuse')
        shutil.copy2(ROOT / 'platform/godot/project/render_workload_capture.gd',
                     project / 'render_workload_capture.gd')
    else:
        project = stage_project(ROOT / 'platform/godot/project', project,
                                'RoadWars Render Workload ' + args.label)
    binary_hash = hashlib.sha256((project / 'bin/roadwars_godot.dll').read_bytes()).hexdigest()
    executable = Path(load_config()['godot_executable'])
    if not args.reuse_project:
        subprocess.run([str(executable), '--headless', '--audio-driver', 'Dummy', '--path', str(project), '--editor',
                        '--import', '--quit'], check=True, timeout=120)
    summaries = {}
    for scenario in args.scenario or ['no_overlay', 'weapons', 'replay', 'track_switch', 'mine_hit']:
        output = destination / (scenario + '.json')
        command = [str(executable), '--audio-driver', 'Dummy', '--path', str(project), '--script',
                   'res://render_workload_capture.gd', '--', '--frame-trace', '--race', '--debug',
                   '--race-track=Dark Forest', '--race-vehicle=Animal', '--race-ai=0' if scenario == 'mine_hit' else '--race-ai=5',
                   '--race-laps=10', '--race-seed=6' if scenario == 'mine_hit' else '--race-seed=1', '--race-replay-seconds=60',
                   '--game-dir=' + str(game_directory()), '--workload=' + scenario,
                   '--workload-output=' + str(output)]
        if args.fixed_render_clock:
            command[1:1] = ['--fixed-fps', '120']
        if args.pipeline:
            command.append('--workload-pipeline=' + args.pipeline)
        if args.reuse_project:
            command.append('--legacy-workload-baseline')
        if scenario in ('no_overlay', 'mine_hit'):
            command.append('--no-debug-overlay')
        peaks = {}
        with (destination / (scenario + '.log')).open('w', encoding='utf-8') as log:
            child = subprocess.Popen(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
            start = time.monotonic()
            while child.poll() is None:
                for key, value in process_memory(child).items():
                    peaks[key] = max(peaks.get(key, 0), value)
                if time.monotonic() - start > 120:
                    child.kill()
                    child.wait()
                    raise RuntimeError('Workload timed out: ' + scenario)
                time.sleep(.1)
        log_text = (destination / (scenario + '.log')).read_text(encoding='utf-8')
        if child.returncode or 'ROADWARS_RENDER_WORKLOAD_OK' not in log_text or 'ERROR:' in log_text:
            raise RuntimeError(log_text)
        data = json.loads(output.read_text())
        rows = data['frames']
        if len(rows) != 240:
            raise RuntimeError('Expected 240 measured fixed-tick frames')
        summary = {'frames': len(rows), 'dll_sha256': binary_hash,
                   'fixed_render_clock': args.fixed_render_clock, 'pipeline': args.pipeline, **peaks,
                   'godot_static_peak_bytes': data['godot_static_peak_bytes'],
                   'draw_calls_mean': statistics.mean(data['draw_calls'])}
        for key in ('host_us', 'combat_visuals_us', 'render_cpu_ms', 'render_gpu_ms'):
            values = sorted(row[key] for row in rows)
            summary[key] = {'mean': statistics.mean(values), 'p99': values[237]}
        for key in ('scratch_allocations', 'scratch_allocated_bytes', 'particle_uploads',
                    'particle_upload_bytes', 'particle_triangle_bytes',
                    'particle_array_submissions', 'particle_empty_skips',
                    'transform_submissions', 'transform_skips', 'packed_buffer_detaches'):
            summary[key] = sum(row[key] for row in rows)
        creations = {key: sum(row[key] for row in rows)
                     for key in ('particles', 'instances', 'meshes', 'materials', 'textures', 'audio_voices')}
        summary['resource_creations'] = creations
        if scenario == 'mine_hit':
            summary['peak_rise'] = data['peak_rise']
        if args.check_combat_reuse and scenario in ('weapons', 'mine_hit') and any(creations.values()):
            raise RuntimeError(f'Unexpected resource creation during {scenario}: {creations}')
        summaries[scenario] = summary
        print(scenario, json.dumps(summary), flush=True)
    (destination / 'summary.json').write_text(json.dumps(summaries, indent=2))
    print('Retained workload data:', destination)


if __name__ == '__main__':
    main()
