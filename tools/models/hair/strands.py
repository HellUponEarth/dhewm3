# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The strands painted on the strips, one picture for all hair: strands_d (grey, the materials colour it) and strands_orm
(shade between the strands, roughness, a number of its own for every strand, see hair_surface.glsl).

	strands.py OUTPUT_FOLDER
"""
import sys
import numpy as np
from PIL import Image

W, H, SCALE = 1024, 512, 2		# the strands are drawn twice as large
# what each tile holds: number of strands, width in pixels, how far they spread, how much of the strip the shortest one covers.
# A strip is rarely more than 40 pixels wide on screen, so most "strands" are locks of a few hairs; the thin ones fray them.
LONG = [((14, 7.0, 0.40, 0.55), (22, 3.0, 0.46, 0.45))]*4 + [((3, 5.0, 0.36, 0.4), (10, 3.0, 0.46, 0.3))]*2
SHORT = [((4, 9.0, 0.36, 0.6), (3, 6.0, 0.42, 0.5))]*8
# left, top, width, height in 1/8 and 1/4 of the picture: brows and beards have short tiles, stretched ones would blur into blobs
PLACES = [(i, 0, 1, 4) for i in range(6)] + [(6+i%2, i//2, 1, 1) for i in range(8)]
DENSE, WISPY, COARSE = range(0, 4), range(4, 6), range(6, 14)

def place(tile):
    """u0, v0, width, height of tiles"""
    return np.array(PLACES, 'f4')[tile]*(1/8, 1/4, 1/8, 1/4)

def paint(seed=7):
    rng = np.random.default_rng(seed); w, h = W*SCALE, H*SCALE; tile = w//8
    color, alpha = np.full((h, w), 0.8, 'f4'), np.zeros((h, w), 'f4'); orm = np.zeros((h, w, 3), 'f4'); orm[:] = (0.7, 0.36, 0.5)
    columns = np.arange(tile)+0.5
    for kinds, (left, top, _, high) in zip(LONG+SHORT, PLACES):
        high = high*h//4; v = (np.arange(high)+0.5)/high; rows = slice(top*h//4, top*h//4+high), slice(left*tile, (left+1)*tile)
        strands = [kind for kind in kinds for _ in range(kind[0])]; rng.shuffle(strands)
        for k, (_, width, spread, shortest) in enumerate(strands):
            depth = k/max(len(strands)-1, 1); length = rng.uniform(shortest, 1.0); start = rng.uniform(0, 0.16)
            # strands of a lock start side by side and lean towards each other at the tip
            x0 = rng.uniform(-spread, spread); x1 = x0*rng.uniform(0.6, 1.0)+rng.normal(0, 0.05)
            s = np.clip(v/length, 0, 1); x = x0+(x1-x0)*s**1.6+0.02*np.sin(s*rng.uniform(3, 7)+rng.uniform(0, 6))
            half = 0.5*width*SCALE*rng.uniform(0.6, 1.2)*np.clip((1-s)*3.5, 0, 1)**0.7*(v < length)*np.clip((v-start)/0.08, 0, 1)
            d = np.abs(columns[None]-(0.5+np.clip(x, -0.47, 0.47))[:, None]*tile)
            cover = np.clip(half[:, None]-d+0.5, 0, 1); round_ = np.sqrt(np.clip(1-(d/np.maximum(half[:, None], 1))**2, 0, 1))
            light = rng.uniform(0.72, 1.0)*(0.75+0.25*depth)
            c = color[rows]; c[:] = c*(1-cover)+cover*light*(0.8+0.2*round_)
            a = alpha[rows]; a[:] = np.maximum(a, cover)
            shade = (0.55+0.45*np.clip(v/0.45, 0, 1))[:, None]*(0.7+0.3*depth); which, rough = rng.random(), rng.uniform(0.30, 0.42)
            o = orm[rows]; o[:] = o*(1-cover[..., None])+cover[..., None]*np.stack([shade*np.ones_like(d), np.full_like(d, rough), np.full_like(d, which)], -1)
    small = lambda a: a.reshape(H, SCALE, W, SCALE, -1).mean((1, 3))
    # the colour of the gaps shows at the edges and in the small mips: the mean of the strands
    weight = small(alpha); mean = small(color*alpha)/np.maximum(weight, 1e-3); mean = np.where(weight > 0.02, mean, 0.72)
    return np.concatenate([mean.repeat(3, -1), weight], -1), small(orm)

def save(folder):
    d, orm = paint(); byte = lambda a: (np.clip(a, 0, 1)*255+0.5).astype('u1')
    Image.fromarray(byte(d), 'RGBA').save(folder+'/strands_d.tga'); Image.fromarray(byte(orm), 'RGB').save(folder+'/strands_orm.tga')

if __name__ == '__main__': save(sys.argv[1])
