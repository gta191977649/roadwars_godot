"""Copy a Godot validation project with an isolated user-data namespace."""
import argparse
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]


def stage_project(source: Path, destination: Path, name: str) -> Path:
    source = source.resolve()
    destination = destination.resolve()
    if not destination.is_relative_to(ROOT / 'build') or destination == ROOT / 'build':
        raise ValueError('Validation project must be a subdirectory of build')
    if not (source / 'project.godot').is_file() or destination.is_relative_to(source):
        raise ValueError('Validation source must be a different Godot project')
    shutil.copytree(source, destination, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('bin', '.godot'))
    project = destination / 'project.godot'
    lines = project.read_text(encoding='utf-8').splitlines()
    if not any(line.startswith('config/name=') for line in lines):
        raise ValueError('Validation source must declare its application name')
    lines = ['config/name=' + json.dumps(name) if line.startswith('config/name=') else line
             for line in lines]
    project.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    (destination / '.godot').mkdir(exist_ok=True)
    (destination / '.godot/extension_list.cfg').write_text('res://roadwars.gdextension\n',
                                                         encoding='utf-8')
    (destination / 'bin').mkdir(exist_ok=True)
    for suffix in ('.dll', '.so', '.dylib'):
        library = source / 'bin' / ('roadwars_godot' + suffix)
        if library.is_file():
            shutil.copy2(library, destination / 'bin' / library.name)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'platform/godot/project')
    parser.add_argument('--destination', type=Path, default=ROOT / 'build/native-validation')
    parser.add_argument('--name', default='RoadWars Native Validation')
    args = parser.parse_args()
    print(stage_project(args.source, args.destination, args.name))


if __name__ == '__main__':
    main()
