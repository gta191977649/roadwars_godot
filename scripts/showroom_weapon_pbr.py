"""Author showroom normal/ORM maps in the stock UV layouts; no source image is sampled."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

SHEETS = ('xweapons1', 'xweapons2', 'xweapons3', 'xengine', 'armor')


def bake(name, seed):
    size = 256
    y, x = np.indices((size, size), dtype=float)
    rng = np.random.default_rng(seed)
    grain = rng.normal(0, 1, (size, size))
    height = .012 * grain + .008 * np.sin(y * 2.4)
    rough = np.full((size, size), .39)
    metal = np.full((size, size), .84)
    ao = np.ones((size, size))

    def region(x0, y0, x1, y1):
        return (x >= x0) & (x < x1) & (y >= y0) & (y < y1)

    def material(mask, metallic, roughness):
        metal[mask] = metallic
        rough[mask] = roughness

    def ribs(mask, axis, pitch, amplitude=.16):
        height[:] += mask * amplitude * np.cos(axis * (2 * np.pi / pitch))

    def holes(mask, x0, y0, pitch, radius):
        row = np.floor((y - y0) / pitch + .5)
        dx = (x - x0 - (row % 2) * pitch * .5 + pitch * .5) % pitch - pitch * .5
        dy = (y - y0 + pitch * .5) % pitch - pitch * .5
        distance = np.sqrt(dx * dx + dy * dy)
        recess = np.exp(-((distance / radius) ** 4)) * mask
        height[:] -= .85 * recess
        ao[:] -= .18 * recess
        rough[:] += .05 * recess

    def bore(cx, cy, radius):
        distance = np.sqrt((x-cx)**2+(y-cy)**2)
        inset = np.exp(-((distance/radius)**4))
        height[:] -= 1.05*inset
        height[:] += .20*np.exp(-((distance-radius*1.17)/1.4)**2)
        ao[:] -= .22*inset
        material(distance < radius+4, .91, .30)

    def plate(x0, y0, x1, y1):
        mask = region(x0,y0,x1,y1)
        edge = np.minimum.reduce((x-x0,x1-x,y-y0,y1-y))
        height[:] += mask*.42*np.clip(edge/3.,0,1)

    if name == 'xweapons1':
        material(region(65, 132, 178, 256), .02, .76)  # grips and battery markings
        material(region(177, 141, 256, 256), .12, .57)  # coated canisters
        material(region(0, 0, 256, 27), .10, .54)  # labels and painted bands
        holes(region(0, 96, 64, 194), 14, 106, 19, 4.2)
        ribs(region(66, 111, 174, 138), y, 5)
        ribs(region(65, 140, 100, 250), x, 7, .10)
        # The top receiver blocks have shallow stamped seams, not raised labels.
        ribs(region(64, 28, 224, 96), x, 23, .10)
        bore(30,224,9.8)
    elif name == 'xweapons2':
        material(region(0, 0, 143, 96), .17, .44)  # violet coated receiver
        material(region(193, 0, 256, 96), .77, .32)
        material(region(0, 96, 103, 158), .05, .62)  # decals and grip faces
        material(region(104, 97, 222, 120), .94, .25)  # machined barrel
        material(region(76, 63, 142, 81), .02, .80)
        material(region(144, 83, 218, 96), .02, .80)
        holes(y >= 159, 8, 168, 16, 4.8)
        holes(region(144, 0, 192, 82), 153, 8, 15, 4.1)
        ribs(region(76, 63, 142, 81), x, 5, .25)
        ribs(region(144, 83, 218, 96), x, 5, .25)
        ribs(region(104, 97, 222, 120), x, 2, .015)
        bore(16.5,137.5,10.0)
        bore(240,84,10.0)
        plate(194,1,254,95)
    elif name == 'xweapons3':
        material(y < 64, .10, .59)  # painted explosive casings
        material(region(107, 64, 256, 97), .03, .64)
        material(region(0, 122, 39, 158), .02, .65)
        material(region(0, 158, 256, 237), .10, .56)
        material(region(36, 128, 105, 158), .78, .31)  # brass cartridges
        ribs(region(151, 98, 256, 157), x + y * .22, 8, .30)
        ribs(y >= 237, y, 6, .12)
        plate(1,65,49,121)
        plate(55,65,104,121)
        for cy in (74,95,115):
            for cx in (65,82,98):
                height[:] += .70*np.exp(-(((x-cx)**2+(y-cy)**2)/5.)**2)
    elif name == 'xengine':
        material(region(0, 0, 256, 116), .92, .29)
        material(region(0, 117, 256, 140), .66, .38)
        material(region(0, 141, 190, 256), .12, .46)
        material(region(194, 165, 256, 256), .90, .27)
        ribs(region(0, 37, 100, 114), x, 18, .21)
        ribs(region(0, 117, 164, 140), x, 6, .22)
        ribs(region(194, 165, 256, 256), y, 17, .13)
    else:  # Coated armour plates with exposed fasteners.
        material(np.ones_like(x, dtype=bool), .22, .48)
        for cy in (9, 120, 137, 247):
            for cx in (9, 120, 137, 247):
                distance = np.sqrt((x - cx) ** 2 + (y - cy) ** 2)
                height[:] += .70 * np.exp(-((distance / 4.0) ** 4))
                material(distance < 5, .91, .29)
        ribs(np.ones_like(x, dtype=bool), x, 128, .08)
        ribs(np.ones_like(x, dtype=bool), y, 128, .08)
        for y0 in (1,129):
            for x0 in (1,129):
                plate(x0,y0,x0+125,y0+125)

    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * .5
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * .5
    normal = np.stack((-dx, dy, np.ones_like(x)), axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    orm = np.stack((ao, rough + grain * .009, metal), axis=-1)
    encode = lambda array: Image.fromarray(np.rint(np.clip(array, 0, 1) * 255).astype(np.uint8))
    return encode(normal * .5 + .5), encode(orm)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for index, name in enumerate(SHEETS):
        for suffix, image in zip(('normal', 'orm'), bake(name, 710 + index)):
            path = args.output / (name + '_' + suffix + '.png')
            image.save(path)
            sidecar = Path(str(path) + '.import')
            if not sidecar.exists():
                sidecar.write_text('[remap]\nimporter="texture"\ntype="CompressedTexture2D"\n\n'
                    '[params]\ncompress/mode=3\ncompress/normal_map=2\n'
                    'mipmaps/generate=true\nprocess/fix_alpha_border=false\n'
                    'detect_3d/compress_to=0\n', encoding='utf-8')
