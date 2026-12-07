"""Bake periodic OpenGL detail normals from material recipes in physical units."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

# Tile width, characteristic feature diameter and height amplitude in metres.
RECIPES = {
    "compacted_dirt": (.64, .035, .0016),
    "loose_dirt": (.64, .050, .0030),
    "gravel": (.80, .068, .0060),
    "asphalt": (.48, .018, .0009),
    "concrete": (.48, .028, .0008),
    "wood": (.80, .040, .0016),
    "sand": (.80, .075, .0028),
    "grass": (.72, .055, .0022),
    "snow": (1.2, .12, .0032),
    "ice": (1., .12, .0007),
    "metal": (1., .08, .0010),
    "brick": (1., .0625, .0020),
    "stone": (1., .0625, .0024),
}


def bake(kind, size, width, feature, amplitude, frequency, seed, micro=False):
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[:size, :size] / size
    k = np.fft.fftfreq(size) * size
    cells = max(2, round(width * frequency / feature))
    if cells > size // 3:
        raise ValueError("Increase resolution to resolve these features")

    def noise(fx, fy):
        spectrum = np.fft.fft2(rng.normal(size=(size, size)))
        band = np.exp(-.5 * ((k[None, :] / fx)**2 + (k[:, None] / fy)**2))
        field = np.fft.ifft2(spectrum * band).real
        return (field - field.mean()) / max(field.std(), 1e-8)

    def grains():
        # Wrap cell IDs but leave displacements in local coordinates at the seam.
        centers = rng.uniform(.12, .88, (cells, cells, 2))
        radius = rng.uniform(.32, .72, (cells, cells))
        height = rng.uniform(.45, 1, (cells, cells))
        ix, iy = (x*cells).astype(int), (y*cells).astype(int)
        field = np.zeros_like(x)
        for j in (-1, 0, 1):
            for i in (-1, 0, 1):
                row, col = (iy+j) % cells, (ix+i) % cells
                dx = x*cells - ix - i - centers[row,col,0]
                dy = y*cells - iy - j - centers[row,col,1]
                d2 = (dx*dx+dy*dy) / radius[row,col]**2
                field += height[row,col] * np.maximum(0, 1-d2)**2
        return field

    if kind == "wood":
        warp = noise(1.5, 2.5)
        phase = 2*np.pi*cells*y + .48*warp
        field = .40*np.sin(phase) + .22*noise(2, cells) + .08*noise(5, cells*2)
    elif kind in ("sand", "snow"):
        field = .36*noise(cells*.42, cells*.60) + .08*grains()
    elif kind == "grass":
        field = .25*noise(cells*.6, cells) + .18*grains()
    elif kind == "ice":
        field = .16*noise(cells*.5, cells) + .08*noise(2, cells)
    elif kind in ("brick", "stone", "metal") and not micro:
        # Lay shallow joints in the original UV frame. The separate micro band
        # describes face texture, so it does not repeat the joints at 4x scale.
        cols, rows = {"brick": (8, 4), "stone": (16, 16), "metal": (12, 12)}[kind]
        v = y*rows
        u = x*cols + (.5*(np.floor(v) % 2) if kind == "brick" else 0)
        edge = np.minimum(.5-np.abs(u % 1-.5), .5-np.abs(v % 1-.5))
        field = .75*np.minimum(edge/.12, 1.) + .07*noise(cells, cells)
    elif kind in ("brick", "stone", "metal"):
        field = .12*noise(cells*.65, cells)
    elif kind == "concrete":
        field = -.45*grains() + .13*noise(cells/3, cells/3)
    elif kind in ("gravel", "asphalt"):
        field = grains() + .10*noise(cells, cells)
    else:
        coarse = .24 if kind == "compacted_dirt" else .48
        field = coarse*grains() + .20*noise(cells*.55, cells*.55) + .08*noise(cells, cells)
    height = field * amplitude
    spacing = 2 * width / size
    dx = (np.roll(height,-1,1) - np.roll(height,1,1)) / spacing
    dy = (np.roll(height,-1,0) - np.roll(height,1,0)) / spacing
    normal = np.stack((-dx, dy, np.ones_like(dx)), axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    return Image.fromarray(np.rint((normal*.5+.5)*255).astype(np.uint8))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    p.add_argument("--material", choices=RECIPES)
    p.add_argument("--size", type=int, default=256)
    p.add_argument("--seed", type=int, default=71603)
    p.add_argument("--width", type=float)
    p.add_argument("--feature-size", type=float)
    p.add_argument("--height-amplitude", type=float)
    p.add_argument("--frequency", type=float, default=1)
    a = p.parse_args()
    if not 16 <= a.size <= 4096 or any(v is not None and (not np.isfinite(v) or v <= 0)
        for v in (a.width, a.feature_size, a.height_amplitude, a.frequency)):
        p.error("Use positive finite dimensions and a resolution between 16 and 4096")
    a.output.mkdir(parents=True, exist_ok=True)
    for index, (kind, (width, feature, height)) in enumerate(RECIPES.items()):
        if a.material and a.material != kind:
            continue
        for layer, ratio in (("meso", 1.), ("micro", .25)):
            image = bake(kind, a.size, (a.width or width)*ratio,
                         (a.feature_size or feature)*ratio, (a.height_amplitude or height)*ratio,
                         a.frequency, a.seed+2*index+int(layer=="micro"), micro=layer=="micro")
            image.save(a.output / f"{kind}_{layer}.png")


if __name__ == "__main__":
    main()
