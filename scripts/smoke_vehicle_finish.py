"""Render the complete vehicle roster and probe finish reflections in an isolated project."""
import argparse
from pathlib import Path
import shutil
import subprocess

from local_config import ROOT, game_directory, load_config, runtime_executable
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--driver', choices=('vulkan', 'opengl3'), default='vulkan')
    parser.add_argument('--roster', action='store_true', help='Render all twelve chassis')
    parser.add_argument('--headlights-only', action='store_true', help='Run only garage/race headlight checks')
    parser.add_argument('--showroom-only', action='store_true', help='Check Garage equipment and six paint liquids')
    parser.add_argument('--paint-bloom-only', action='store_true', help='Check real-light paint highlights and Bloom per scene')
    args = parser.parse_args()
    variant = args.driver + ('-paint-bloom' if args.paint_bloom_only else '-showroom' if args.showroom_only else '')
    destination = ROOT / 'build/vehicle-material-validation' / variant
    project = stage_project(ROOT / 'platform/godot/project', destination / 'project',
                            'RoadWars Vehicle Material Validation ' + variant)
    imported = ROOT / 'platform/godot/project/.godot/imported'
    if imported.is_dir():
        shutil.copytree(imported, project / '.godot/imported', dirs_exist_ok=True)
    output = destination / 'captures'
    output.mkdir(exist_ok=True)
    editor = Path(load_config()['godot_executable'])
    console = editor.with_name(editor.stem + '_console.exe')
    if console.is_file():
        editor = console
    result = subprocess.run([str(editor), '--headless', '--audio-driver', 'Dummy',
                             '--path', str(project), '--editor', '--import', '--quit'],
                            capture_output=True, text=True, timeout=120)
    log = result.stdout + result.stderr
    (destination / 'import.log').write_text(log, encoding='utf-8')
    if result.returncode or 'ERROR:' in log:
        raise RuntimeError('Vehicle material import failed: ' + log[-3000:])
    base = [str(runtime_executable()), '--audio-driver', 'Dummy', '--path', str(project),
            '--resolution', '1120x630', '--fixed-fps', '60', '--rendering-driver', args.driver,
            '--rendering-method', 'forward_plus' if args.driver == 'vulkan' else 'gl_compatibility']
    assets = ['--game-dir=' + str(game_directory()), '--no-debug-overlay']

    def run(label, script, arguments, marker):
        captures = output / label
        captures.mkdir(exist_ok=True)
        result = subprocess.run(base + ['--script', 'res://' + script, '--'] + assets +
                                ['--capture-output=' + str(captures)] + arguments,
                                capture_output=True, text=True, timeout=180)
        log = result.stdout + result.stderr
        (destination / (label + '.log')).write_text(log, encoding='utf-8')
        if result.returncode or marker not in log or 'ERROR:' in log or 'leaked' in log.lower():
            raise RuntimeError(label + ' failed: ' + log[-4000:])
        print(label + ': ' + marker, flush=True)

    if args.paint_bloom_only:
        run('garage-paint-bloom','vehicle_paint_bloom_test.gd',[], 'ROADWARS_PAINT_BLOOM_OK')
        for track in ['Venom Beach','City Assault','Underground','Jackknife']:
            run(track.lower().replace(' ','-')+'-paint-bloom','vehicle_paint_bloom_test.gd',
                ['--race','--race-track='+track,'--race-vehicle=Animal','--race-ai=2','--race-seed=31'],
                'ROADWARS_PAINT_BLOOM_OK')
        return
    if args.showroom_only:
        run('showroom-material', 'showroom_material_test.gd', [], 'ROADWARS_SHOWROOM_MATERIAL_OK')
        return
    if args.roster and not args.headlights_only:
        run('roster', 'vehicle_finish_test.gd', [], 'ROADWARS_VEHICLE_FINISH_OK')
    if not args.headlights_only:
        run('wheel-shine', 'wheel_shine_test.gd', [], 'ROADWARS_WHEEL_SHINE_OK')
        run('damage-material', 'damage_material_test.gd', ['--race', '--race-track=City Assault',
            '--race-vehicle=Animal', '--race-ai=2', '--race-seed=31'], 'ROADWARS_DAMAGE_MATERIAL_OK')
        for label, track in [('closed-tunnel','Coliseum'),('underwater-tunnel','Jackknife'),('station','Underground')]:
            run(label, 'vehicle_shelter_test.gd', ['--race', '--race-track='+track,
                '--race-vehicle=Animal', '--race-ai=2', '--race-seed=31'], 'ROADWARS_VEHICLE_SHELTER_OK')
    run('garage-headlight', 'headlight_test.gd', [], 'ROADWARS_HEADLIGHT_OK')
    run('race-headlight', 'headlight_test.gd', ['--race', '--race-track=City Assault',
        '--race-vehicle=Animal', '--race-ai=2', '--race-seed=31'], 'ROADWARS_HEADLIGHT_OK')
    for label, track in ([] if args.headlights_only else [('daylight', 'City Assault'), ('dark', 'Jackknife')]):
        run(label, 'classic_pipeline_test.gd', ['--race', '--race-track=' + track,
            '--race-vehicle=Animal', '--race-ai=2', '--race-seed=31'], 'ROADWARS_CLASSIC_PIPELINE_OK')
    if args.driver == 'vulkan' and not args.headlights_only:
        run('garage-reflection', 'vehicle_reflection_test.gd', [], 'ROADWARS_REFLECTION_OK')
        run('race-reflection', 'vehicle_reflection_test.gd', ['--race', '--race-track=City Assault',
            '--race-vehicle=Animal', '--race-ai=2', '--race-seed=31'], 'ROADWARS_REFLECTION_OK')
    print('Vehicle material captures: ' + str(output))


if __name__ == '__main__':
    main()
