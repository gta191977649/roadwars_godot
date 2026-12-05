"""Build and stage the pinned, size-optimized Windows Godot export template."""
import argparse
import hashlib
import json
import runpy
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOCK = json.loads((ROOT / 'scripts/dependencies.lock.json').read_text())


def run(command, cwd):
    subprocess.run([str(item) for item in command], cwd=cwd, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'build/tools/godot-size-src')
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args()
    if sys.platform != 'win32' or args.jobs < 1:
        raise ValueError('Requires Windows and a positive --jobs count')
    source = args.source.resolve()
    commit = LOCK['godot_engine_commit']
    if not source.exists():
        source.parent.mkdir(parents=True, exist_ok=True)
        run(['git', 'init', source], ROOT)
        run(['git', 'remote', 'add', 'origin', 'https://github.com/godotengine/godot.git'], source)
        run(['git', 'fetch', '--depth', '1', 'origin', commit], source)
        run(['git', 'checkout', '--detach', 'FETCH_HEAD'], source)
    actual = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=source, text=True).strip()
    changes = subprocess.check_output(['git', 'status', '--porcelain', '--untracked-files=no'],
                                      cwd=source, text=True).strip()
    if actual != commit or changes:
        raise ValueError('Engine source must be clean and match the locked commit: ' + commit)
    profile = ROOT / 'platform/godot/template_size.py'
    settings = runpy.run_path(str(profile))
    options = [key + '=' + ('yes' if value else 'no') if isinstance(value, bool)
               else key + '=' + str(value)
               for key, value in settings.items() if not key.startswith('_')]
    # Platform defaults override profile-file values unless supplied explicitly.
    run([sys.executable, '-m', 'SCons', *options, '-j' + str(args.jobs)], source)
    binary = source / 'bin/godot.windows.template_release.x86_64.roadwars_size.exe'
    if not binary.is_file():
        raise ValueError('Missing compiled template: ' + str(binary))
    # Install only a completed template; keep the full template as a fallback.
    destination = ROOT / 'build/tools/export_templates-size' / (LOCK['godot_version'] + '.stable')
    destination.mkdir(parents=True, exist_ok=True)
    output = destination / 'windows_release_x86_64.exe'
    shutil.copy2(binary, output)
    (destination / 'version.txt').write_text(LOCK['godot_version'] + '.stable\n')
    environment = json.loads((source / '.scons_env.json').read_text())
    compiler = environment['CXX']
    metadata = {
        'engine_commit': commit,
        'profile_sha256': hashlib.sha256(profile.read_bytes()).hexdigest(),
        'template_sha256': hashlib.sha256(output.read_bytes()).hexdigest(),
        'template_bytes': output.stat().st_size,
        'build_options': {key: environment[key] for key in settings if not key.startswith('_')},
        'compiler': subprocess.check_output([compiler, '--version'], text=True).splitlines()[0],
    }
    (destination / 'roadwars_template.json').write_text(json.dumps(metadata, indent=2) + '\n')
    print('Size-optimized template:', output, flush=True)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
