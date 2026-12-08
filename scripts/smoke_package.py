"""Run the exported Windows EXE without the repository or developer configuration."""
import argparse
from pathlib import Path
import os
import json
import tempfile
import shutil
import subprocess
import sys
from local_config import ROOT, game_directory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, default=ROOT / 'bin/Release')
    parser.add_argument('--render', action='store_true', help='Also exercise both GPU backends and the embedded backend probe')
    args = parser.parse_args()
    package = args.package.resolve()
    if sorted(p.name for p in package.iterdir()) != ['RoadWars-RE.exe', 'roadwars_godot.dll']:
        raise ValueError('Expected exactly the embedded-pack EXE and extension DLL')
    base = Path(tempfile.mkdtemp(prefix='package-smoke-', dir=ROOT / 'build'))
    assets = base / 'assets'
    assets.mkdir(parents=True, exist_ok=True)
    # Private read-only test copies: hard links avoid copying the original archives.
    def copy_asset(source, destination):
        if Path(destination).exists(): return destination
        try: os.link(source, destination)
        except OSError: shutil.copy2(source, destination)
        return destination
    shutil.copytree(game_directory(), assets, copy_function=copy_asset, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.exe', '*.dll', 'config.local.json'))
    copy_asset(game_directory() / 'RoadWars.exe', assets / 'RoadWars.exe')
    def run(name, binary, cwd, arguments, expected=None, engine_args=None, headless=True,
            failure='Original game assets were not found'):
        log = base / (name + '.log')
        command = [str(binary), '--audio-driver', 'Dummy', '--quit-after', '12' if headless else '60', '--log-file', str(log)]
        if headless:
            command.append('--headless')
        command += (engine_args or []) + arguments
        result = subprocess.run(command, cwd=cwd, capture_output=True, timeout=60)
        output = log.read_text(encoding='utf-8', errors='replace') if log.exists() else ''
        if expected is None:
            if not result.returncode or failure not in output:
                raise ValueError(name + ': expected a headless missing-assets failure: ' + output)
        elif result.returncode or 'ERROR:' in output or 'leaked' in output.lower() or ('ROADWARS_ASSETS_READY: ' + str(expected).replace('\\', '/')) not in output:
            raise ValueError(name + ': ' + output)
        print('PASS', name, flush=True)
    for relative in ['', 'bin', 'Cars/Animal/portable-bin']:
        destination = assets / relative
        destination.mkdir(parents=True, exist_ok=True)
        for name in ['RoadWars-RE.exe', 'roadwars_godot.dll']:
            shutil.copy2(package / name, destination / name)
        run('ancestor-' + (relative.replace('/', '-') or 'root'), destination / 'RoadWars-RE.exe', base, [], assets)
    isolated = base / 'isolated'
    isolated.mkdir(exist_ok=True)
    for name in ['RoadWars-RE.exe', 'roadwars_godot.dll']:
        shutil.copy2(package / name, isolated / name)
    # The shipped package has no config. A private fixture verifies that only
    # explicit --debug may read an executable-adjacent developer configuration.
    (isolated / 'config.local.json').write_text(json.dumps({'game_dir': str(assets)}), encoding='utf-8')
    run('isolated-no-config', isolated / 'RoadWars-RE.exe', base, [])
    run('direct-debug', isolated / 'RoadWars-RE.exe', base, ['--debug'], assets)
    run('separated-debug', isolated / 'RoadWars-RE.exe', base, ['--', '--debug'], assets)
    run('isolated-explicit', isolated / 'RoadWars-RE.exe', base, ['--', '--game-dir=' + str(assets)], assets)
    run('isolated-race', isolated / 'RoadWars-RE.exe', base, ['--', '--game-dir=' + str(assets), '--race', '--race-ai=1', '--race-track=Dark Forest', '--race-vehicle=Animal'], assets)
    wrong = base / 'wrong-version'
    wrong.mkdir()
    for name in ['Data.pkh', 'Data.pak']:
        copy_asset(assets / name, wrong / name)
    for name in ['Cars', 'Tracks', 'Sfx']:
        (wrong / name).mkdir()
    (wrong / 'RoadWars.exe').write_bytes(b'unsupported version')
    for name in ['RoadWars-RE.exe', 'roadwars_godot.dll']:
        shutil.copy2(package / name, wrong / name)
    (wrong / 'config.local.json').write_text(json.dumps({'game_dir': str(wrong)}), encoding='utf-8')
    for name, arguments in [('detected', []), ('explicit', ['--', '--game-dir=' + str(wrong)]),
                             ('debug-config', ['--', '--debug'])]:
        run('wrong-version-' + name, wrong / 'RoadWars-RE.exe', base, arguments,
            failure='Unsupported Road Wars game version')
    if args.render:
        binary = assets / 'RoadWars-RE.exe'
        for driver, method in [('vulkan', 'forward_plus'), ('opengl3', 'gl_compatibility')]:
            backend = ['--rendering-driver', driver, '--rendering-method', method]
            run(driver + '-frontend', binary, base, [], assets, backend, False)
            run(driver + '-race', binary, base,
                ['--', '--race', '--race-ai=1', '--race-track=Dark Forest', '--race-vehicle=Animal'],
                assets, backend, False)
            probe = base / (driver + '-probe.txt')
            log = base / (driver + '-probe.log')
            result = subprocess.run([str(binary), '--audio-driver', 'Dummy', '--log-file', str(log), '--quit-after', '120',
                *backend, '--position', '-10000,-10000', '--resolution', '64x64',
                '--script', 'res://graphics_backend_probe.gd', '--', '--graphics-probe-output=' + str(probe),
                '--require-resource=res://smoke_volume.gdshader'],
                cwd=base, capture_output=True, timeout=60)
            output = log.read_text(encoding='utf-8', errors='replace') if log.exists() else ''
            if (result.returncode or 'ERROR:' in output or not probe.is_file() or
                    probe.read_text().strip() != driver):
                raise ValueError(driver + ': embedded exported backend probe failed: ' + output)
            print('PASS ' + driver + '-embedded-probe', flush=True)
    print('ROADWARS_PACKAGE_SMOKE_OK')
    return 0

if __name__ == '__main__':
    try: sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
