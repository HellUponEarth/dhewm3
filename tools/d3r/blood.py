#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""
blood.py - remakes the blood that Doom 3's mappers put on walls and floors (splats, smears, hand and foot prints, bloody
writing, the pentagram, running blood), from the player's own copy of the game.

The originals are 128 pixels for a splat as wide as a door, darken the wall like a shadow, and 4 of 10 are pulled out of
shape by the level's texture mapping. For each one this makes

  *_d    thickness of the blood (rgb) and what it covers (alpha). The engine works the color out from the thickness
         (decalTransmittance), so the blood of the levels and the blood of fights are the same red
  *_n    normal map of the liquid: round drops, pools with a round edge and a level surface that mirrors the room
  *_orm  occlusion, roughness, metal: wet pools are smooth, thin smears and dried rims are rough

and splats also in four more shapes in which the drops are round when the level stretches the decal that much. A material's
name ends with the proportions it is for, like splat6_1x2. The engine picks one for each decal when it loads a level
(R_AddDecalShapes in LevelDecals.cpp, r_decalShapes); without that it shows the original's proportions.

    py -3 -m pip install numpy scipy "pillow>=11.2"
    py -3 blood.py --game "D:/GOGGames/DOOM 3"

writes <game>/D3R/zz_d3r_blood.pk4. To start a change: DECALS says how each picture is made, splat() draws the drops,
surface() turns the shape into thickness, normals and roughness, MATERIAL is what the game reads.

The result is made from id Software's pictures: never commit it or upload it (docs/Licensing.md).
"""

import argparse
import glob
import io
import os
import re
import zipfile
import zlib
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

SHAPES = (0.25, 0.5, 1.0, 2.0, 4.0)     # width : height, relative to the original picture
PIXELS = 1024 * 1024        # of a splat; wide and narrow shapes get the same number in other proportions

# name: how it is made, options
#   splat   drops and pools, drawn again in every shape. tile = the picture repeats from left to right,
#           wall = blood sprayed on the foot of a wall
#   marks   prints, smears and writing: the original's outline, sharpened. size = width in pixels
#   stream  blood that runs down a wall for ever
DECALS = {"textures/decals/splat%d" % i: ("splat", {}) for i in range(1, 17)}
DECALS.update({
    "textures/decals/splat17": ("splat", {"tile": True, "wall": True}),
    "textures/decals/splat18": ("splat", {"tile": True, "wall": True}),
    "textures/decals/splat19": ("splat", {"tile": True, "wall": True}),
    "textures/decals/smear01": ("marks", {"size": 1024, "shapes": True, "thick": 0.55}),
    "textures/decals/handprint01": ("marks", {"size": 512, "thick": 0.45}),
    "textures/decals/handprint02": ("marks", {"size": 512, "thick": 0.45}),
    "textures/decals/footprint01": ("marks", {"size": 256, "thick": 0.4}),
    "textures/decals/footprint01r": ("marks", {"size": 256, "thick": 0.4}),
    "textures/decals/bootprint01": ("marks", {"size": 256, "thick": 0.4}),
    "textures/decals/drip2": ("marks", {"size": 256, "thick": 0.8}),
    "textures/decals/alphabet_bloody_d01b": ("marks", {"size": 2048, "thick": 0.6, "edge": 0.5}),
    "textures/decals/alphabet_bloody_d02b": ("marks", {"size": 2048, "thick": 0.6, "edge": 0.5}),
    "textures/hell/pentabloodtastic1": ("marks", {"size": 2048, "thick": 0.6, "edge": 0.5}),
    "textures/decals/blood_drip1": ("stream", {}),
})
FADES = ("footprint", "bootprint")      # the game leaves these behind the player and fades them (decalFade)

GLOSS = 0.35            # share of the light a pool mirrors when looked at from above. Water: 0.02, hardly visible in dark rooms

MATERIAL = """%(name)s
{
	qer_editorimage %(image)s
	DECAL_MACRO
	noShadows
	nonsolid
	noimpact
	pbrMap %(orm)s
	pbrParms -1 0
	decalTransmittance 0.644 0.003 0.005 1.0	// the light left after 1 mm of blood, as in the gore pack
	decalThickness 2.0				// mm where the diffuse map is white
	{
		blend diffusemap
		map %(image)s
%(stage)s	}
	{
		blend bumpmap
		map %(normal)s
%(bump)s	}
	{
		blend specularmap
		map _white
		rgb %(gloss)s
	}
}
"""


# --- the game's pictures -----------------------------------------------------------------------------------

class Game:
    """the pictures and materials of the game's own archives; later archives win, like in the engine"""

    def __init__(self, folder):
        self.files = {}
        for path in sorted(glob.glob(os.path.join(folder, "base", "pak*.pk4"))):
            z = zipfile.ZipFile(path)
            for i in z.infolist():
                self.files[i.filename.lower()] = (z, i)

    def read(self, name):
        z, i = self.files[name]
        return z.read(i)

    def materials(self):
        """name: text of each material"""
        out = {}
        for f in sorted(self.files):
            if not re.fullmatch(r"materials/[^/]+\.mtr", f):
                continue
            t = self.read(f).decode("latin1")
            t = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", t, flags=re.S))
            for m in re.finditer(r"(\S+)\s*\{((?:[^{}]|\{[^{}]*\})*)\}", t):
                out.setdefault(m.group(1).lower(), m.group(2))
        return out

    def coverage(self, name, text):
        """how much light the decal takes away, 0 to 1"""
        m = re.search(r"\bmap\s+(textures/\S+)", text, re.I)
        path = m.group(1).lower()
        path = path if path.endswith(".tga") else path + ".tga"
        a = np.asarray(Image.open(io.BytesIO(self.read(path))).convert("RGB")).astype(np.float32) / 255
        inverse = re.search(r"gl_zero\s*,\s*gl_one_minus_src_color", text, re.I)
        return a.max(2) if inverse else 1 - a.min(2)


# --- drawing ----------------------------------------------------------------------------------------------

def smooth(a, lo, hi):
    t = np.clip((a - lo) / (hi - lo), 0, 1)
    return t * t * (3 - 2 * t)


def noise(h, w, cell, rng, octaves=4):
    """isotropic noise, mean 0, about -1 to 1, that repeats at the edges"""
    out = np.zeros((h, w), np.float32)
    amp = 1.0
    for _ in range(octaves):
        gh, gw = max(2, round(h / cell)), max(2, round(w / cell))
        g = rng.standard_normal((gh, gw)).astype(np.float32)
        y, x = np.arange(h) * gh / h, np.arange(w) * gw / w
        yy, xx = np.meshgrid(y, x, indexing="ij")
        out += amp * ndi.map_coordinates(g, [yy, xx], order=3, mode="grid-wrap")
        amp *= 0.5
        cell = max(cell / 2, 2)
    return out * 0.6


def resize(a, h, w, mode):
    """cubic, so that edges of the small original become smooth curves"""
    y = (np.arange(h) + 0.5) * a.shape[0] / h - 0.5
    x = (np.arange(w) + 0.5) * a.shape[1] / w - 0.5
    return ndi.map_coordinates(a, np.meshgrid(y, x, indexing="ij"), order=3, mode=mode)


def warp(a, amount, cell, rng, tile):
    h, w = a.shape
    y, x = np.meshgrid(np.arange(h, dtype=np.float32), np.arange(w, dtype=np.float32), indexing="ij")
    mode = "grid-wrap" if tile else "nearest"
    return ndi.map_coordinates(a, [y + amount * noise(h, w, cell, rng), x + amount * noise(h, w, cell, rng)], order=1, mode=mode)


def stamp(field, drop, cy, cx, tile):
    """lays a drop into the picture, the larger value wins"""
    h, w = field.shape
    dh, dw = drop.shape
    ys = np.arange(dh) + int(round(cy - dh / 2))
    xs = np.arange(dw) + int(round(cx - dw / 2))
    ok_y = (ys >= 0) & (ys < h)
    ok_x = np.ones(dw, bool) if tile else (xs >= 0) & (xs < w)
    if not ok_y.any() or not ok_x.any():
        return
    at = np.ix_(ys[ok_y], xs[ok_x] % w)
    field[at] = np.maximum(field[at], drop[np.ix_(ok_y, ok_x)])


def round_drop(radius, length, angle, rng):
    """a drop as a field that is 0.5 at its edge; one that hit at an angle has a tail"""
    r = int(radius * (length + 1.0) + 4)
    y, x = np.mgrid[-r:r + 1, -r:r + 1].astype(np.float32)
    u, v = x * np.cos(angle) + y * np.sin(angle), -x * np.sin(angle) + y * np.cos(angle)
    u = np.where(u > 0, u / length, u)
    width = np.where(u > 0, 1 - 0.55 * np.clip(u / radius, 0, 1), 1)
    a = np.arctan2(v, u)
    wobble = 1 + 0.05 * np.sin(2 * a + rng.uniform(0, 6)) + 0.04 * np.sin(3 * a + rng.uniform(0, 6))
    d = np.hypot(u, v / width) / wobble
    return np.clip(0.5 + (radius - d) * 0.25, 0, 1)


def spray(cover):
    """Without the haze between the drops. The original gets darker from the top to the bottom as a whole, taken as
    blood that is one flat sheet, which hides the writing that delta4 and delta5 have on the same walls."""
    h, w = cover.shape
    detail = cover - ndi.gaussian_filter(cover, (12, 20), mode=("nearest", "wrap"))
    # the sheet at the foot of the wall ends in tongues of all heights
    rng = np.random.default_rng(17)
    tongues = sum(ndi.gaussian_filter1d(rng.standard_normal(w), c, mode="wrap") * np.sqrt(c) * a for c, a in ((14, 0.13), (5, 0.10), (2, 0.05)))
    down = np.linspace(0, 1, h)[:, None] + tongues[None, :]
    sheet = 0.5 * smooth(down, 0.62, 1.0) - 0.16 * (1 - smooth(down, 0.0, 0.6))
    return np.clip(0.36 + detail * 1.3 + sheet, 0, 1)


def splat(cover, shape, tile, rng):
    """The original's drops and pools at the size and proportions of the new picture. Pools are stretched with the
    picture, drops keep their shape and only move. Returns a field that is 0.5 at the edge of the blood,
    and where it lies deep."""
    ch, cw = cover.shape
    aspect = cw / ch * shape
    w = 2 ** int(round(np.log2(np.sqrt(PIXELS * aspect)) + 0.01))
    h = int(np.clip(2 ** round(np.log2(w / aspect)), 256, 2048))
    k = 8
    side = "grid-wrap" if tile else "constant"
    big = resize(cover, ch * k, cw * k, side)
    # the originals have a haze and the pattern of a floor around the blood
    solid = ndi.gaussian_filter(big, k * 0.35, mode="wrap" if tile else "constant") - 0.36
    holes, count = ndi.label(solid <= 0)        # specks of floor inside a pool are noise of the small original
    small = ndi.sum_labels(np.ones_like(holes), holes, np.arange(count + 1)) < 14 * k * k
    small[0] = False
    solid = np.where(small[holes], 0.05, solid)
    big = np.where(small[holes], np.maximum(big, 0.5), big)
    labels, count = ndi.label(solid > 0)
    boxes = ndi.find_objects(labels)
    sizes = ndi.sum_labels(np.ones_like(labels), labels, np.arange(1, count + 1)) / (k * k)
    sx, sy = w / (cw * k), h / (ch * k)
    scale = np.sqrt(sx * sy)
    unit = scale * k            # pixels per pixel of the original

    pool = np.zeros_like(big)
    field = np.zeros((h, w), np.float32)
    for i, box in enumerate(boxes):
        if sizes[i] < 0.6:
            continue
        mine = labels[box] == i + 1
        bh, bw = mine.shape
        if sizes[i] > 70 or (tile and bw > cw * k * 0.5):
            pool[box] = np.where(mine, big[box], pool[box])
            continue
        pad = 2 * k
        drop = np.pad(np.where(mine, solid[box], -0.1), pad, constant_values=-0.2)
        drop = ndi.gaussian_filter(drop, k * 0.3)
        drop = ndi.zoom(drop, scale, order=1) if abs(scale - 1) > 0.01 else drop
        cy, cx = (box[0].start + bh / 2) * sy, (box[1].start + bw / 2) * sx
        stamp(field, np.clip(0.5 + drop * 5, 0, 1), cy, cx, tile)

    # pools: torn edges and fingers at the size of real ones, whatever the stretch
    if pool.any():
        p = resize(pool, h, w, side)
        p = warp(p, unit * 1.0, unit * 6, rng, tile)
        p = warp(p, unit * 0.5, unit * 2.5, rng, tile)
        p = ndi.gaussian_filter(p, unit * 0.45, mode="wrap" if tile else "constant")
        field = np.maximum(field, np.clip(0.5 + (p - 0.40) * 3, 0, 1))

    # the fine spray that 128 pixels could not hold: most of it near the blood, flying away from its middle
    near = ndi.gaussian_filter((field > 0.5).astype(np.float32), unit * 7, mode="wrap" if tile else "constant")
    weight = near.ravel() ** 1.5
    if weight.sum() > 0:
        total = weight.sum()
        yy, xx = np.mgrid[0:h, 0:w]
        my, mx = (yy.ravel() * weight).sum() / total, (xx.ravel() * weight).sum() / total
        n = 420
        for at in rng.choice(h * w, n, p=weight / total):
            y, x = divmod(int(at), w)
            r = unit * 0.14 * (1 + rng.pareto(2.6))
            r = min(r, unit * 1.0)
            if r < 1.2:
                r = 1.2
            stamp(field, round_drop(r, 1 + abs(rng.normal(0, 0.7)), np.arctan2(y - my, x - mx) + rng.normal(0, 0.25), rng), y, x, tile)

    field = ndi.gaussian_filter(field, 0.7, mode="wrap" if tile else "nearest")
    # nothing may be cut off at the edge of the picture, except where it repeats and at the foot of a wall
    margin = 0.04 * min(h, w)
    # where the original was dark the blood lies deep
    body = smooth(ndi.gaussian_filter(warp(resize(cover, h, w, side), unit, unit * 5, rng, tile), unit * 0.8,
                                      mode="wrap" if tile else "nearest"), 0.30, 0.80)
    ragged = 1 + 0.5 * noise(h, w, unit * 4, rng)
    edge = np.minimum(np.arange(h) + 0.5, np.arange(h)[::-1] + 0.5 + (margin * 9 if tile else 0))[:, None] * np.ones((1, w))
    if not tile:
        edge = np.minimum(edge, np.minimum(np.arange(w) + 0.5, np.arange(w)[::-1] + 0.5)[None, :])
    field = field * smooth(edge / margin * ragged, 0.25, 1.0)
    return field, body, unit


def surface(field, unit, rng, tile, body=None, thick=1.0, film=0.4):
    """Turns the outline into blood. Returns thickness, coverage, normal and roughness.
    field: 0.5 at the edge. body: where the original was dark, 0 to 1"""
    wrap = "wrap" if tile else "nearest"
    h, w = field.shape
    inside = field > 0.5
    if tile:
        pad = min(w, 256)
        dist = ndi.distance_transform_edt(np.pad(inside, ((0, 0), (pad, pad)), mode="wrap"))[:, pad:-pad]
    else:
        dist = ndi.distance_transform_edt(inside)
    dist = dist.astype(np.float32)
    # surface tension: the edge is round and the middle level
    rim = unit * 1.1
    height = np.sqrt(np.clip(1 - (1 - np.clip(dist / rim, 0, 1)) ** 2, 0, 1))
    level = height
    # large splats are no even layer: the blood was flung away in places and left a thin film with a thicker rim
    thin = smooth(noise(h, w, unit * 9, rng, 5), 0.0, 0.9) * smooth(dist, rim * 1.2, rim * 4) * film
    if body is not None:
        thin = 1 - (1 - thin) * (0.3 + 0.7 * body)
    # thin blood dries from the outside: the rim keeps more of it
    thin *= 0.55 + 0.45 * smooth(dist, 0, rim * 1.5)
    height = height * (1 - 0.88 * thin)
    height = ndi.gaussian_filter(height, max(1.0, unit * 0.08), mode=wrap)
    coverage = smooth(field, 0.30, 0.62)
    # drops smaller than a millimetre are thin too
    small = np.clip(ndi.gaussian_filter(np.clip(dist / rim, 0, 1), unit * 0.8, mode=wrap) * 1.6, 0.35, 1)
    thickness = np.clip(height * (0.45 + 0.55 * small) * thick, 0, 1)

    # t grows downwards in the picture, and the engine's green axis with it
    # Only the edge is curved: thin or thick, the blood lies level.
    level = level * (0.5 + 0.5 * small) * unit * 0.30
    level = ndi.gaussian_filter(level, max(0.8, unit * 0.06), mode=wrap)
    gy = np.gradient(np.pad(level, 1, mode="wrap" if tile else "edge"), axis=0)[1:-1, 1:-1]
    gx = np.gradient(np.pad(level, 1, mode="wrap" if tile else "edge"), axis=1)[1:-1, 1:-1]
    # Slopes this small would only come out of the compressed texture as steps, and each step mirrors
    # another part of the room.
    slope = np.hypot(gx, gy)
    keep = smooth(slope, 0.05, 0.16)
    gx, gy = gx * keep, gy * keep
    n = np.dstack([-gx, -gy, np.ones_like(gx)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)

    # a mirror where it is deep, rougher where only a film is left or the edge dried
    dried = np.clip(1 - height * 1.3, 0, 1)
    roughness = 0.04 + 0.24 * dried ** 1.5 + 0.10 * thin * (0.5 + 0.5 * np.clip(noise(h, w, unit * 0.8, rng, 3), -1, 1))
    occlusion = 1 - 0.25 * np.clip(coverage - height, 0, 1)
    return thickness, coverage, n, np.clip(roughness, 0.03, 1), occlusion


def streaks(a, unit, rng):
    """noise drawn out along the strokes of a picture, about -1 to 1"""
    h, w = a.shape
    g = ndi.gaussian_filter(a, unit * 0.5)
    gy, gx = np.gradient(g)
    s = unit * 1.5
    xx, yy, xy = (ndi.gaussian_filter(p, s) for p in (gx * gx, gy * gy, gx * gy))
    along = 0.5 * np.arctan2(2 * xy, xx - yy) + np.pi / 2
    dx, dy = np.cos(along).astype(np.float32), np.sin(along).astype(np.float32)
    fine = noise(h, w, max(unit * 0.35, 2), rng, 2)
    total = fine.copy()
    steps, stride = 14, max(unit * 0.22, 1)
    start = np.meshgrid(np.arange(h, dtype=np.float32), np.arange(w, dtype=np.float32), indexing="ij")
    for way in (-1, 1):
        y, x = start[0].copy(), start[1].copy()
        py, px = dy * way, dx * way
        for _ in range(steps):
            y += py * stride
            x += px * stride
            iy, ix = np.clip(y, 0, h - 1).astype(np.intp), np.clip(x, 0, w - 1).astype(np.intp)
            total += fine[iy, ix]
            ny, nx = dy[iy, ix], dx[iy, ix]
            turn = np.where(ny * py + nx * px < 0, -1, 1)      # a direction has no sign
            py, px = ny * turn, nx * turn
    return np.clip(total / total.std() * 0.5, -1.5, 1.5)


def marks(cover, size, shape, rng, edge=0.4):
    """prints, smears, writing: the original's own outline and its light and dark, without its blur"""
    ch, cw = cover.shape
    aspect = cw / ch * shape
    w = size if shape >= 1 else int(size * max(shape, 0.5))
    h = int(np.clip(2 ** round(np.log2(w / aspect)), 256, 2048))
    unit = np.sqrt(w / cw * h / ch)
    a = resize(cover, h, w, "nearest")
    a = warp(a, unit * 0.22, unit * 1.6, rng, False)
    strokes = streaks(a, unit, rng)
    a = a + 0.10 * strokes * smooth(a, 0.1, 0.5)
    field = np.clip(0.5 + (a - edge) * 4, 0, 1)
    body = np.clip(smooth(ndi.gaussian_filter(a, unit * 0.2), edge, 0.95) + 0.3 * strokes, 0, 1)
    return ndi.gaussian_filter(field, 0.7), body, unit


def stream(rng):
    """Blood that keeps running down a wall: strands that join and part. Repeats from top to bottom; the ripples of the
    normal map run down it, its outline stands still."""
    h, w = 1024, 1024
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    a = np.zeros((h, w), np.float32)
    turn = 2 * np.pi * y / h
    for i in range(26):
        c = 0.5 + 0.17 * rng.normal()
        c = np.clip(c, 0.16, 0.84) * w
        path = c + w * (0.035 * np.sin(turn * rng.integers(1, 3) + rng.uniform(0, 6)) + 0.012 * np.sin(turn * rng.integers(3, 7) + rng.uniform(0, 6)))
        width = w * rng.uniform(0.008, 0.04) * (1 + 0.3 * np.sin(turn * rng.integers(1, 4) + rng.uniform(0, 6)))
        a = np.maximum(a, np.exp(-((x - path) / width) ** 2) * rng.uniform(0.7, 1.0))
        a = a + 0.15 * np.exp(-((x - path) / (width * 1.5)) ** 2)
    a = a + 0.05 * noise(h, w, 24, rng)
    a *= smooth(np.minimum(x, w - x), 10, 80)
    return np.clip(0.5 + (a - 0.38) * 2.5, 0, 1), np.clip(a, 0, 1)


def ripples(rng, h=512, w=512):
    """normal map of blood running down, repeats on all sides"""
    a = noise(h, w * 4, 90, rng, 3)      # long in the direction it runs
    a = ndi.zoom(a, (1, 0.25), order=1)[:, :w]
    b = noise(h, w, 90, rng, 3)
    level = ndi.gaussian_filter(a * 5.0 + b * 6.0, 4, mode="wrap")
    gy = (np.roll(level, -1, 0) - np.roll(level, 1, 0)) / 2
    gx = (np.roll(level, -1, 1) - np.roll(level, 1, 1)) / 2
    n = np.dstack([-gx, -gy, np.ones_like(gx)])
    return n / np.linalg.norm(n, axis=2, keepdims=True)


# --- files ------------------------------------------------------------------------------------------------

def tga(a):
    out = io.BytesIO()
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)).save(out, format="TGA", compression="tga_rle")
    return out.getvalue()


def shape_name(aspect):
    n = round(np.log2(aspect))
    return "_%dx%d" % (2 ** max(n, 0), 2 ** max(-n, 0))


def make(job):
    """all files of one shape of one decal, and its materials"""
    name, kind, options, shape, cover = job
    has_shapes = kind == "splat" or options.get("shapes")
    suffix = shape_name(cover.shape[1] / cover.shape[0] * shape) if has_shapes else ""
    rng = np.random.default_rng(zlib.crc32((name + suffix).encode()))
    tile = options.get("tile", False)
    bump, stage = "", ""
    if kind == "splat":
        field, body, unit = splat(spray(cover) if options.get("wall") else cover, shape, tile, rng)
        thickness, alpha, n, rough, ao = surface(field, unit, rng, tile, body)
        if options.get("wall"):     # goes on under the floor, a rim there would show as a gap
            foot = len(alpha) // 40
            for a in (thickness, alpha, n, rough, ao):
                a[-foot:] = a[-foot - 1]
    elif kind == "marks":
        field, body, unit = marks(cover, options["size"], shape, rng, options.get("edge", 0.4))
        thickness, alpha, n, rough, ao = surface(field, unit, rng, False, body, options["thick"] * 1.3, film=0.2)
    else:
        field, body = stream(rng)
        thickness, alpha, n, rough, ao = surface(field, 9.0, rng, True, None, 0.9, film=0.2)
        n = ripples(rng)
        bump = "\t\ttranslate 0, time * -0.1\n"
    base = "textures/d3r/blood/" + name.split("/")[-1] + suffix
    if any(f in name for f in FADES):
        stage = "\t\tclamp\n\t\trgba decalFade[(time - Parm3)/(parm4 - parm3)]\n\t\tvertexColor\n"
    files = {
        base + "_d.tga": tga(np.dstack([thickness, thickness, thickness, alpha])),
        base + "_n.tga": tga(n * 0.5 + 0.5),
        base + "_orm.tga": tga(np.dstack([ao, rough, np.zeros_like(ao)])),
    }
    # the original's name shows the original's proportions, for engines and models that don't pick
    names = [name + suffix] + ([name] if suffix and shape == 1 else [])
    text = "".join(MATERIAL % {"name": n_, "image": base + "_d.tga", "normal": base + "_n.tga", "orm": base + "_orm.tga",
                       "gloss": GLOSS, "stage": stage, "bump": bump} for n_ in names)
    return name + suffix, files, text


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--game", required=True, help="folder of Doom 3")
    p.add_argument("--out", help="pack to write, default <game>/D3R/zz_d3r_blood.pk4")
    p.add_argument("--only", help="regular expression for the names of the decals")
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    a = p.parse_args()
    game = Game(a.game)
    texts = game.materials()
    jobs = []
    for name, (kind, options) in DECALS.items():
        if a.only and not re.search(a.only, name):
            continue
        cover = game.coverage(name, texts[name])
        shapes = SHAPES if kind == "splat" or options.get("shapes") else (1.0,)
        jobs += [(name, kind, options, s, cover) for s in shapes]
    out = a.out or os.path.join(a.game, "D3R", "zz_d3r_blood.pk4")
    with ProcessPoolExecutor(a.jobs) as pool, zipfile.ZipFile(out + ".new", "w", zipfile.ZIP_DEFLATED) as z:
        mtr = ["// Written by tools/d3r/blood.py: the blood of the levels, wet and in full detail.\n"]
        for name, files, text in pool.map(make, jobs):
            for f, data in files.items():
                z.writestr(f, data)
            mtr.append(text)
            print(name)
        z.writestr("materials/00_d3r_blood.mtr", "\n".join(mtr))
    os.replace(out + ".new", out)
    print("%s: %d pictures, %.0f MB" % (out, len(jobs) * 3, os.path.getsize(out) / 1e6))


if __name__ == "__main__":
    main()
