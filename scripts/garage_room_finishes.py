"""Bake original UV-layout workshop finishes. RG are tangent-space normals,
B is perceptual roughness and A is metallic. No game texture is sampled.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

SHEETS = ("gfloor", "gposts", "gceil", "gdoor", "glift", "gparts", "gcage",
          "machinefront", "machinetop", "machinegate", "xgskygrill")


def sheet(name, seed):
    size = 256
    y, x = (np.indices((size, size)) + .5) / size
    rng = np.random.default_rng(seed)
    grain = rng.normal(0, 1, x.shape)
    height = .045 * grain
    rough = np.full_like(x, .67)
    metal = np.full_like(x, .24)

    def rib(axis, spacing, width, offset=0):
        distance = abs((axis-offset+spacing/2) % spacing-spacing/2)
        return np.exp(-(distance/width)**2)

    def region(x0, y0, x1, y1):
        return (x >= x0) & (x < x1) & (y >= y0) & (y < y1)

    def steel(mask, polish=.45):
        rough[mask] = polish
        metal[mask] = .72

    if name in ("gfloor", "gposts"):
        spacing = .25 if name == "gfloor" else .5
        height -= .55*(rib(x,spacing,.010)+rib(y,spacing,.009))
        height += (.16 if name == "gfloor" else .08)*grain
        rough[:] = .88 if name == "gfloor" else .66
        metal[:] = .015 if name == "gfloor" else .22
    elif name == "gceil":
        girder = np.maximum(rib(x,.30,.019,.095),
                            .58*np.maximum(rib(x+y,.30,.015),rib(x-y,.30,.015)))
        height += .68*girder
        steel(girder > .32)
    elif name in ("gdoor", "gparts", "gcage"):
        panel = region(.19,.43,.81,1)
        steel(~panel,.57)
        height += .5*(rib(x,1,.012,.19)+rib(x,1,.012,.81))
        if name == "gcage":
            wire = np.maximum(rib(x+y,.115,.007),rib(x-y,.115,.007))
            height += panel*.55*wire
            steel(panel & (wire>.22))
        elif name == "gdoor":
            height += panel*.49*(rib(x,.18,.010,.23)+rib(y,.20,.009,.44))
        else:
            height += panel*.4*rib(x,.058,.006,.20)
            steel(panel & (rib(x,.058,.006,.20)>.45))
    elif name == "glift":
        piston = y>.72
        steel(piston,.33)
        height += piston*.055*rib(y,.025,.005)
        height += .47*(rib(y,1,.012,.16)+rib(y,1,.012,.52)+rib(y,1,.012,.70))
        steel((y<.15) | region(.30,.20,.70,.46),.48)
    elif name == "machinefront":
        rails = (x<.25) | (x>.74)
        steel(rails,.45)
        height += rails*.46*rib(x,.082,.009)
        height += (~rails)*.36*rib(y,.42,.014,.14)
    elif name == "machinetop":
        access = region(.31,.29,.70,.68)
        steel(access)
        height += .58*access + region(.1,.78,.9,.95)*.45*rib(x,.047,.007)
    elif name == "machinegate":
        wire = np.maximum(rib(x+y,.0625,.005),rib(x-y,.0625,.005))
        height += .64*wire + .50*rib(y,.5,.014)
        steel(wire>.16)
    else:
        steel(np.ones_like(x,dtype=bool),.52)
    dx = (np.roll(height,-1,1)-np.roll(height,1,1))*.5
    dy = (np.roll(height,-1,0)-np.roll(height,1,0))*.5
    nz = 1 / np.sqrt(1 + dx*dx + dy*dy)
    rgba = np.stack((.5-.5*dx*nz,.5+.5*dy*nz,rough+.014*grain,metal),axis=-1)
    return Image.fromarray(np.rint(np.clip(rgba,0,1)*255).astype(np.uint8))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output",type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    for i,name in enumerate(SHEETS):
        sheet(name,520+i).save(args.output/(name+".png"))
