"""Export a standalone executable with an embedded pack and the selected native extension."""
import argparse
import json
import hashlib
import os
import platform
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from local_config import ROOT, load_config
from godot_engine_patch import patch_digest
from build import build_lock, build_target

DEPENDENCIES = json.loads((ROOT / 'scripts/dependencies.lock.json').read_text())
VERSION = DEPENDENCIES['godot_version']
TARGETS = {
    'win32': ('Windows', 'windows', 'roadwars_godot.dll', 'RoadWars-RE.exe', 'windows_release_x86_64.exe'),
    'linux': ('Linux', 'linux', 'roadwars_godot.so', 'RoadWars-RE.x86_64', 'linux_release.x86_64'),
    'darwin': ('macOS', 'macos', 'roadwars_godot.dylib', 'RoadWars-RE.app', 'macos.zip'),
}

def size_templates():
    directory = ROOT / 'build/tools/export_templates-size' / (VERSION + '.stable')
    metadata_path = directory / 'roadwars_template.json'
    if sys.platform != 'win32' or not metadata_path.is_file():
        return None
    metadata = json.loads(metadata_path.read_text())
    binary = directory / 'windows_release_x86_64.exe'
    profile = ROOT / 'platform/godot/template_size.py'
    if (metadata.get('engine_commit') != DEPENDENCIES['godot_engine_commit'] or
            metadata.get('engine_patch_sha256') != patch_digest() or
            metadata.get('profile_sha256') != hashlib.sha256(profile.read_bytes()).hexdigest() or
            not binary.is_file() or
            metadata.get('template_sha256') != hashlib.sha256(binary.read_bytes()).hexdigest()):
        raise ValueError('Size template is stale or modified; run python scripts/build_template.py')
    return directory


def default_templates():
    optimized = size_templates()
    if optimized:
        return optimized
    if sys.platform == 'win32':
        base = Path(os.environ.get('APPDATA', Path.home() / 'AppData/Roaming')) / 'Godot'
    elif sys.platform == 'darwin':
        base = Path.home() / 'Library/Application Support/Godot'
    else:
        base = Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share')) / 'godot'
    installed = base / 'export_templates' / (VERSION + '.stable')
    local = ROOT / 'build/tools/export_templates' / (VERSION + '.stable')
    return installed if installed.is_dir() else local

def digest(value):
    if isinstance(value, bytes):
        return hashlib.sha256(value).hexdigest()
    hasher = hashlib.sha256()
    with value.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            hasher.update(block)
    return hasher.hexdigest()


def package_outputs(directory, executable, library):
    if {p.name for p in directory.iterdir()} != {executable, library}:
        return None
    if not all((directory / name).is_file() for name in (executable, library)):
        return None
    return {name: digest(directory / name) for name in (executable, library)}


def archive_export_residue(directory, executable, library):
    """Preserve known interrupted-export files outside the distributable directory."""
    directory = directory.resolve()
    if directory.parent != (ROOT / 'bin').resolve() or directory.name not in {'Debug', 'Release'}:
        raise ValueError('Unsafe package output directory: ' + str(directory))
    temporary_executable = Path(executable).with_suffix('.tmp').name
    temporary_library = re.compile(re.escape(library) + r'~RF[0-9a-f]+\.TMP', re.IGNORECASE)
    residue = [path for path in directory.iterdir()
               if not path.is_symlink() and path.is_file() and
               (path.name == temporary_executable or temporary_library.fullmatch(path.name))]
    if not residue:
        return
    archive_root = ROOT / 'build/package-residue'
    archive_root.mkdir(parents=True, exist_ok=True)
    archive = Path(tempfile.mkdtemp(prefix=directory.name + '-', dir=archive_root))
    for path in residue:
        try:
            path.rename(archive / path.name)
        except PermissionError as error:
            raise ValueError('Export temporary file is in use; close the running game and retry: ' +
                             str(path)) from error
    print('Archived interrupted export files to ' + str(archive), flush=True)


def sync_stage(stage, files, digests):
    # Preserve imported textures and the generated sidecars of current resources.
    for directory, folders, names in os.walk(stage):
        parent = Path(directory)
        if parent.resolve() != parent:
            raise ValueError('Unsafe staged directory: ' + str(parent))
        if parent == stage and '.godot' in folders:
            folders.remove('.godot')
        for name in names:
            path = parent / name
            relative = path.relative_to(stage).as_posix()
            if relative in files or (path.suffix in {'.uid', '.import'} and
                                     relative[:-len(path.suffix)] in files):
                continue
            path.unlink()
    for name, value in files.items():
        path = stage / name
        if path.resolve() != path:
            raise ValueError('Unsafe staged file: ' + str(path))
        if path.is_file() and digest(path) == digests[name]:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        if isinstance(value, bytes):
            path.write_bytes(value)
        else:
            shutil.copyfile(value, path)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--godot', type=Path, help='Matching Godot editor executable')
    parser.add_argument('--templates-dir', type=Path, help='Matching export template directory (default: validated size template, then installed templates)')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument("--config", choices=["Debug", "Release"], default="Release")
    parser.add_argument("--skip-build", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    if args.jobs < 1:
        raise ValueError('--jobs must be positive')
    if sys.platform not in TARGETS:
        raise ValueError('Supported native packaging hosts: Windows, Linux, macOS')
    if sys.platform != 'darwin' and platform.machine().lower() not in {'amd64', 'x86_64'}:
        raise ValueError('Windows/Linux package presets currently require an x86_64 native host')
    preset, target, library, executable, template = TARGETS[sys.platform]
    # Debug/Release selects the C++ extension; both use the standalone release host.
    template_path = (args.templates_dir or default_templates()).resolve() / template
    print('Export template:', template_path, flush=True)
    version_file = template_path.parent / 'version.txt'
    if not template_path.is_file() or not version_file.is_file() or version_file.read_text().strip() != VERSION + '.stable':
        raise ValueError(f'Missing matching Godot {VERSION} export templates: {template_path}. Install templates or pass --templates-dir.')
    config = load_config() if (ROOT / 'config.local.json').is_file() else {}
    godot = str(args.godot or config.get('godot_executable') or shutil.which('godot') or shutil.which('godot4') or '')
    if not godot:
        raise ValueError('Pass --godot or put the matching Godot editor on PATH')
    if sys.platform == 'win32':
        console = Path(godot).with_name(Path(godot).stem + '_console.exe')
        if console.is_file(): godot = str(console)
    if not godot:
        raise ValueError('Pass --godot or put the matching Godot editor on PATH')
    editor_version = subprocess.check_output([godot, '--version'], text=True).strip()
    if not editor_version.startswith(VERSION + '.'):
        raise ValueError('Godot editor version does not match ' + VERSION)
    build_preset = 'godot-release' if args.config == 'Release' else 'godot'
    if not args.skip_build:
        build_target(build_preset, args.jobs)
    with build_lock(build_preset):
        extension = ROOT / 'build/artifacts' / build_preset / library
        if not extension.is_file():
            raise ValueError('Native library was not produced: ' + str(extension))
        stage = ROOT / 'build/package-project' / (target + '-' + args.config.lower())
        if stage.resolve() != stage or not stage.is_relative_to(ROOT / 'build/package-project'):
            raise ValueError('Unsafe package staging directory: ' + str(stage))
        source = ROOT / 'platform/godot/project'
        files = {name: source / name for name in (
            'project.godot', 'bootstrap.tscn', 'graphics_backend_probe.gd', 'weather_lights.gd',
            'train_lighting.gd', 'smoke_volume.gdshader',
            'tunnel_water_surface.gd',
            'solar_rays.gd',
            'station_skylight.gd', 'station_skylight.gdshader',
            'water_mirror.gd', 'wheel_water.gd', 'wheel_spray.gdshader', 'corona.gdshader', 'ground_layers.png',
            'ground_layers.png.import', 'vehicle_finishes.png', 'vehicle_finishes.png.import')}
        for folder, suffixes in [('material_lab', ('.png', '.png.import', '.gd', '.cfg')),
                                 ('showroom_finishes', ('.png', '.png.import')),
                                 ('vehicle_structures', ('.png', '.png.import', '.json')),
                                 ('garage_room', ('.png', '.png.import', '.gd', '.gdshader'))]:
            for asset in (source / folder).iterdir():
                if asset.is_file() and asset.name.endswith(suffixes):
                    files[folder + '/' + asset.name] = asset
        files['bin/' + library] = extension
        for dependency in ('imgui', 'imgui-console'):
            files['licenses/' + dependency + '.txt'] = (
                ROOT / 'platform/godot/third_party' / dependency / 'LICENSE.txt')
        manifest = (source / 'roadwars.gdextension').read_text().split('[libraries]')[0]
        key = {'windows': 'windows.x86_64', 'linux': 'linux.x86_64', 'macos': 'macos'}[target]
        files['roadwars.gdextension'] = (
            manifest + '[libraries]\n' + key + ' = "res://bin/' + library + '"\n').encode()
        files['.godot/extension_list.cfg'] = b'res://roadwars.gdextension\n'
        presets = (ROOT / 'platform/godot/export_presets.cfg').read_text()
        index = ['Windows', 'Linux', 'macOS'].index(preset)
        marker = f'[preset.{index}.options]'
        files['export_presets.cfg'] = presets.replace(
            marker, marker + '\ncustom_template/release="' + template_path.as_posix() + '"').encode()
        destination = ROOT / 'bin' / args.config
        destination.mkdir(parents=True, exist_ok=True)
        digests = {name: digest(value) for name, value in files.items()}
        stamp = stage.parent / (stage.name + '.json')
        if sys.platform == 'win32':
            archive_export_residue(destination, executable, library)
            editor = Path(shutil.which(godot) or godot).resolve()
            inputs = dict(files=digests, template=digest(template_path), editor=str(editor),
                          editor_version=editor_version, exporter=digest(Path(__file__)))
            outputs = package_outputs(destination, executable, library)
            try:
                cached = json.loads(stamp.read_text())
            except (OSError, ValueError):
                cached = None
            if outputs and cached == dict(inputs=inputs, outputs=outputs):
                print('Using cached standalone ' + args.config + ' package:', destination, flush=True)
                return 0
            stamp.unlink(missing_ok=True)
        sync_stage(stage, files, digests)
        subprocess.run([godot, '--headless', '--audio-driver', 'Dummy', '--path', str(stage), '--editor', '--import', '--quit'], cwd=stage, check=True)
        subprocess.run([godot, '--headless', '--audio-driver', 'Dummy', '--path', str(stage), '--export-release', preset, str(destination / executable)], cwd=stage, check=True)
        if not (destination / executable).exists():
            raise ValueError('Export did not produce ' + executable)
        if sys.platform == 'win32':
            archive_export_residue(destination, executable, library)
            outputs = package_outputs(destination, executable, library)
            if not outputs:
                found = ', '.join(sorted(path.name for path in destination.iterdir()))
                raise ValueError('Incomplete Windows package: ' + str(destination) +
                                 f'; expected {executable} and {library}; found: {found}')
            stamp.write_text(json.dumps(dict(inputs=inputs, outputs=outputs)))
        print('Standalone ' + args.config + ' package:', destination, flush=True)
    return 0

if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
