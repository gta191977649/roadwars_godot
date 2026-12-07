"""Capture matched native 1440p Original/Enhanced screenshots and comparison sheets."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import zipfile

from PIL import Image, ImageDraw, ImageFont

from local_config import ROOT, game_directory, load_config, resolve_track
from stage_godot_validation import stage_project

SCENES = [('city_assault', 'City Assault', 'urban'),
          ('dark_forest', 'Dark Forest', 'forest'), ('badlands', 'Badlands', 'desert')]
SHOWCASE = [('sea_tunnel_forward', 'Jackknife', 'undersea'),
            ('sea_tunnel_ceiling', 'Jackknife', 'undersea_ceiling'),
            ('venom_sunlight', 'Venom Beach', 'sunlight')]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=('race', 'showcase'), default='race')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--reuse-existing', action='store_true',
                        help='Reuse existing PNG/metadata pairs in the selected output directory')
    args = parser.parse_args()
    output = (args.output or ROOT / 'build' /
              ('promo_showcase' if args.profile == 'showcase' else 'promo_comparisons')).resolve()
    output.mkdir(parents=True, exist_ok=True)
    source = ROOT / 'platform/godot/project'
    project = stage_project(source, ROOT / 'build/promo-comparison-project',
                            'RoadWars Promotional Comparison')
    shutil.copytree(source / '.godot/imported', project / '.godot/imported', dirs_exist_ok=True)
    engine = Path(load_config()['godot_executable'])
    console = engine.with_name(engine.stem + '_console.exe')
    if console.is_file():
        engine = console
    digest = hashlib.sha256((project / 'bin/roadwars_godot.dll').read_bytes()).hexdigest()
    manifest = {'dll_sha256': digest, 'resolution': [2560, 1440], 'render_scale': 1.0,
                'quality': 'Cinematic', 'aa': 'MSAA 4x', 'comparisons': []}
    pairs = []
    scenes = SHOWCASE if args.profile == 'showcase' else SCENES
    for slug, track, shot in scenes:
        metadata = []
        for pipeline, label in enumerate(('original', 'enhanced')):
            destination = output / (slug + '_' + label)
            command = [str(engine), '--audio-driver', 'Dummy', '--fixed-fps', '60',
                       '--rendering-driver', 'vulkan', '--rendering-method', 'forward_plus',
                       '--path', str(project), '--script', 'res://promo_comparison_capture.gd',
                       '--', '--race', '--race-track=' + resolve_track(track),
                       '--race-vehicle=Animal', '--race-ai=5', '--race-seed=31',
                       '--game-dir=' + str(game_directory()), '--no-debug-overlay',
                       '--promo-pipeline=' + str(pipeline), '--promo-shot=' + shot,
                       '--promo-output=' + str(destination)]
            reuse = args.reuse_existing and all(destination.with_suffix(suffix).is_file()
                                                 for suffix in ('.png', '.json'))
            if not reuse:
                result = subprocess.run(command, capture_output=True, text=True, timeout=150)
                log = result.stdout + '\n' + result.stderr
                (output / (slug + '_' + label + '.log')).write_text(log, encoding='utf-8')
                if result.returncode or 'ROADWARS_PROMO_CAPTURE_OK' not in log or 'ERROR:' in log:
                    raise RuntimeError('Capture failed: ' + str(destination) + '\n' + log[-1600:])
            data = json.loads(destination.with_suffix('.json').read_text(encoding='utf-8'))
            if data['graphics']['render_scale'] != 1.0:
                raise AssertionError('Capture is not at native resolution')
            metadata.append(data)
            print(track, label, 'reused' if reuse else 'captured', flush=True)
        for key in ('simulation_ticks', 'race_ticks', 'race_time', 'vehicle_position',
                    'vehicle_heading', 'camera_position', 'camera_target', 'fov'):
            if metadata[0][key] != metadata[1][key]:
                raise AssertionError('Unmatched camera/gameplay: ' + track + '/' + key)
        images = [Image.open(output / (slug + '_' + label + '.png')).convert('RGB')
                  for label in ('original', 'enhanced')]
        sheet = Image.new('RGB', (5120, 1536), '#101318')
        sheet.paste(images[0], (0, 96))
        sheet.paste(images[1], (2560, 96))
        draw = ImageDraw.Draw(sheet)
        try:
            font = ImageFont.truetype('segoeuib.ttf', 42)
            small = ImageFont.truetype('segoeui.ttf', 28)
        except OSError:
            font = ImageFont.load_default(size=42)
            small = ImageFont.load_default(size=28)
        draw.text((32, 20), 'ORIGINAL', font=font, fill='white')
        draw.text((2592, 20), 'ENHANCED', font=font, fill='white')
        title = track.upper() + (' / UNDERSEA TUNNEL' if shot.startswith('undersea') else
                                ' / SUNLIGHT' if shot == 'sunlight' else '')
        draw.text((2524, 32), title, font=small, fill='#b7c0ce', anchor='ra')
        draw.text((5084, 32), title, font=small, fill='#b7c0ce', anchor='ra')
        draw.line((2559, 96, 2559, 1535), fill='#101318', width=2)
        sheet.save(output / (slug + '_comparison.png'))
        if args.profile == 'showcase':
            split = images[0].copy()
            split.paste(images[1].crop((1280, 0, 2560, 1440)), (1280, 0))
            split_draw = ImageDraw.Draw(split)
            split_draw.rectangle((0, 0, 2559, 75), fill='#101318')
            split_draw.text((24, 10), 'ORIGINAL', font=font, fill='white')
            split_draw.text((2536, 10), 'ENHANCED', font=font, fill='white', anchor='ra')
            split_draw.line((1279, 76, 1279, 1439), fill='white', width=2)
            split.save(output / (slug + '_split.png'))
        pairs.append(sheet)
        manifest['comparisons'].append({'track': track, 'shot': shot, 'camera_and_state_matched': True,
                                        'original': slug + '_original.png',
                                        'enhanced': slug + '_enhanced.png'})
    contact = Image.new('RGB', (2560, 768 * len(pairs)), '#101318')
    for row, pair in enumerate(pairs):
        contact.paste(pair.resize((2560, 768), Image.Resampling.LANCZOS), (0, row * 768))
    contact.save(output / 'comparison_overview.png')
    (output / 'capture_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    (output / 'README.txt').write_text(
        'RoadWars Original / Enhanced promotional comparisons\n\n'
        'Six untouched native 2560x1440 game captures; three full-size comparison sheets.\n'
        'Original is on the left, Enhanced on the right. Enhanced uses Cinematic quality.\n'
        'Both sides use native resolution, MSAA 4x, the same vehicle, five AI and seed 31.\n'
        'Camera, FOV, simulation ticks and vehicle state are checked for exact agreement.\n'
        'HUD/debug UI is hidden. Individual captures have no added labels or retouching.\n'
        'Comparison sheets add only a header/divider; the overview is reduced for preview.\n'
        'Showcase split images use the left half of Original and right half of Enhanced\n'
        'at identical camera pixel coordinates; the raw images remain unchanged.\n',
        encoding='utf-8')
    archive = output.parent / ('roadwars_original_vs_enhanced_showcase.zip' if args.profile == 'showcase'
                               else 'roadwars_original_vs_enhanced_promo.zip')
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as bundle:
        for file in sorted(output.iterdir()):
            if file.suffix in ('.png', '.json', '.txt'):
                bundle.write(file, file.name)
    print('Comparison overview:', output / 'comparison_overview.png')
    print('Originals and comparison sheets:', archive)


if __name__ == '__main__':
    main()
