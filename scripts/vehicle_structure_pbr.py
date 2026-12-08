"""Bake shared vehicle material variants and panel relief from host-authored coverage masks."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

# Name, roughness, metalness, clearcoat, micro-relief amplitude.
PROFILES = (
    ('gloss_enamel', .30, 0., .72, .013),
    ('satin_enamel', .43, 0., .28, .020),
    ('cast_alloy', .32, .94, 0., .070),
    ('polished_alloy', .19, .96, 0., .026),
    ('frame_steel', .58, .78, 0., .095),
    ('exposed_steel', .46, .82, 0., .075),
    ('tire_rubber', .84, 0., 0., .085),
    ('matte_trim', .81, 0., 0., .055),
    ('smoked_glass', .13, 0., 0., .0015),
    ('coated_steel', .55, .05, .12, .035),
    ('lamp_glass', .24, 0., 0., .002),
    ('scorched_surface', .78, 0., 0., .100),
)


def normal_from_height(height):
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * .5
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * .5
    normal = np.stack((-dx, dy, np.ones_like(height)), axis=-1)
    return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def encode(array):
    return np.rint(np.clip(array, 0, 1) * 255).astype(np.uint8)


def save(image, output, name):
    path = output / name
    image.save(path)
    sidecar = Path(str(path) + '.import')
    if not sidecar.exists():
        sidecar.write_text('[remap]\nimporter="texture"\ntype="CompressedTexture2D"\n\n'
            '[params]\ncompress/mode=3\ncompress/normal_map=2\nmipmaps/generate=true\n'
            'process/fix_alpha_border=false\ndetect_3d/compress_to=0\n', encoding='utf-8')


def bake(output, coverage):
    output.mkdir(parents=True, exist_ok=True)
    normals = np.zeros((768, 1024, 3), dtype=np.uint8)
    finishes = np.zeros((768, 1024, 4), dtype=np.uint8)
    manifest = []
    for index, (name, rough, metal, coat, strength) in enumerate(PROFILES):
        rng = np.random.default_rng(1400 + index)
        size = 192
        y, x = np.indices((size, size), dtype=float)
        grain = rng.normal(0, 1, (size, size))
        # Periodic structure grain: no seams or decals are invented on painted panels.
        fine = grain * .35 + .25 * np.sin(x * 2 * np.pi / 3)
        if index in (2, 3, 4, 5):
            fine += .65 * np.sin(y * 2 * np.pi / 8) + .12 * np.sin(x * 2 * np.pi / 24)
        if index == 6:
            fine += .4 * np.cos((x + y) * 2 * np.pi / 12)
        height = fine * strength
        normal = normal_from_height(height)
        orm = np.stack((np.full_like(x, .94 if index in (4, 5, 11) else 1.),
                        np.clip(rough + grain * (.008 if index == 8 else .015), .06, .98),
                        np.full_like(x, metal), np.full_like(x, coat)), axis=-1)
        # A 32-texel wrapped border keeps mip filtering inside each structural variant.
        normal = np.pad(encode(normal * .5 + .5), ((32, 32), (32, 32), (0, 0)), mode='wrap')
        orm = np.pad(encode(orm), ((32, 32), (32, 32), (0, 0)), mode='wrap')
        row, column = divmod(index, 4)
        normals[row * 256:(row + 1) * 256, column * 256:(column + 1) * 256] = normal
        finishes[row * 256:(row + 1) * 256, column * 256:(column + 1) * 256] = orm
        manifest.append(dict(index=index, name=name, roughness=rough, metallic=metal,
                             clearcoat=coat, shared_by='all vehicle chassis and liveries'))
    save(Image.fromarray(normals), output, 'structure_normal.png')
    save(Image.fromarray(finishes), output, 'structure_orm.png')
    masks = np.asarray(Image.open(coverage).convert('RGB')) / 255.
    panels = np.zeros_like(masks, dtype=np.uint8)
    for row in range(4):
        for column in range(4):
            tile = masks[row * 256:(row + 1) * 256, column * 256:(column + 1) * 256]
            # Existing window and grille boundaries define recesses; paint graphics do not.
            height = -.65 * tile[..., 0] - .40 * tile[..., 2]
            blurred = Image.fromarray(encode((height + 1.) * .5)).filter(ImageFilter.GaussianBlur(.7))
            height = np.asarray(blurred, dtype=float) / 255. * 2 - 1
            panels[row * 256:(row + 1) * 256, column * 256:(column + 1) * 256] = encode(
                normal_from_height(height) * .5 + .5)
    save(Image.fromarray(panels), output, 'panel_normal.png')
    (output / 'profiles.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--coverage', type=Path,
        default=Path(__file__).resolve().parents[1] / 'platform/godot/project/vehicle_finishes.png')
    args = parser.parse_args()
    bake(args.output, args.coverage)
