#!/usr/bin/env python3
"""
redraw.py - draws pictures of Doom 3 again that are too small for any upscaler: a tyre's tread block was 8 pixels
wide in 2004, so x4 only gives bigger blobs. What is drawn here comes from shapes and noise; the original only says
where the dirt lies, how dark it is and which color it has. The papers of the offices are in papers.py,
the alphabets of the painted signs in letters.py.

    py -3 -m pip install numpy scipy contourpy "pillow>=11.2"
    py -3 redraw.py --game "D:/GOGGames/DOOM 3"

writes <game>/D3R/zz_d3r_redraw.pk4, which goes on top of what d3r.py made. Remove that file to get the upscaled
pictures back. To add a picture: write a function that takes the original (0..1) and returns the new one, and name it
in PICTURES.

The result is made from id Software's pictures: never commit it or upload it (docs/Licensing.md).
"""

import argparse
import glob
import os
import shutil
import tempfile
import zipfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi

import d3cache
import d3r
import letters
import maps as M
import papers


def smooth(a, lo, hi):
    x = np.clip((a - lo) / (hi - lo), 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


def noise(h, w, cell, rng, octaves=4):
    """cloudy noise that tiles, 0..1, evenly spread; cell = size of the largest blobs in pixels, one number or (y, x)"""
    cy, cx = cell if isinstance(cell, tuple) else (cell, cell)
    out = np.zeros((h, w), np.float32)
    for o in range(octaves):
        ny, nx = max(1, round(h * 2 ** o / cy)), max(1, round(w * 2 ** o / cx))
        if min(h / ny, w / nx) < 1.0:
            break
        g = rng.random((ny, nx)).astype(np.float32)
        y, x = np.arange(h, dtype=np.float32) * ny / h, np.arange(w, dtype=np.float32) * nx / w
        out += ndi.map_coordinates(g, np.meshgrid(y, x, indexing="ij"), order=1, mode="grid-wrap") * 0.55 ** o
    # equal shares of every value, so a threshold covers just the share it names
    edges = np.quantile(out[::4, ::4], np.linspace(0.0, 1.0, 129))
    return np.interp(out, edges, np.linspace(0.0, 1.0, 129)).astype(np.float32)


# --- tyre tracks -------------------------------------------------------------------------------------------------

# a truck tyre: lugs on both shoulders and two rows of slanted blocks that interlock. One pitch of the tread, x along
# the track and y across it (-1..1); the last number moves a row along
BLOCKS = (
    ([(0.06, -0.98), (0.70, -1.00), (0.84, -0.66), (0.66, -0.53), (0.12, -0.57), (-0.04, -0.76)], 0.00),
    ([(-0.06, -0.47), (0.52, -0.49), (0.86, -0.27), (1.10, -0.05), (0.50, -0.03), (0.18, -0.21)], 0.12),
    ([(0.50, 0.04), (1.10, 0.06), (0.86, 0.28), (0.52, 0.50), (-0.06, 0.48), (0.18, 0.22)], 0.62),
    ([(0.12, 0.58), (0.66, 0.54), (0.84, 0.67), (0.70, 1.00), (0.06, 0.98), (-0.04, 0.77)], 0.50),
)
SIPES = (((0.36, -0.95), (0.42, -0.62)), ((0.30, -0.44), (0.72, -0.10)), ((0.72, 0.10), (0.30, 0.44)), ((0.42, 0.62), (0.36, 0.95)))


def tread(length, width, pitch, rng):
    """how firmly each point of a straight track was pressed on the floor, 0..1; `width` pixels across"""
    k = 3
    im = Image.new("L", (length * k, width * k), 0)
    draw = ImageDraw.Draw(im)
    X = lambda x, i, move: (x + i + move) * pitch * k
    Y = lambda y: (y * 0.5 + 0.5) * width * k
    for i in range(-2, int(length / pitch) + 2):
        for (block, move), sipe in zip(BLOCKS, SIPES):
            press = int(255 * rng.uniform(0.86, 1.0))
            draw.polygon([(X(x, i, move) + rng.normal(0, 1.2 * k), Y(y) + rng.normal(0, 0.8 * k)) for x, y in block], fill=press)
            if rng.random() < 0.8:      # the thin cut in every block; on worn blocks it is gone
                (x0, y0), (x1, y1) = sipe
                xm, ym = (x0 + x1) / 2 + 0.05, (y0 + y1) / 2
                draw.line([(X(x0, i, move), Y(y0)), (X(xm, i, move), Y(ym)), (X(x1, i, move), Y(y1))], fill=0, width=int(2.2 * k))
    a = np.asarray(im.resize((length, width), Image.BOX), np.float32) / 255.0
    # rubber presses hardest along the rim of a block, so its middle leaves less dirt
    solid = a > 0.4
    depth = ndi.distance_transform_edt(solid)
    return a * (1.0 - 0.28 * smooth(depth, 3.0, width / 14.0))


def tracks(old, lanes, scale=8, pitch=13.4, seed=1):
    """tyre tracks on a white ground that darken the floor. lanes: (y at the left edge, y at the right edge, bend,
    width, share of the dirt, slides the tread along) in pixels of the original"""
    rng = np.random.default_rng(seed)
    h, w = old.shape[0] * scale, old.shape[1] * scale
    dark = 1.0 - old.mean(-1)
    # where the original is dark, with its own tread blurred away
    amount = ndi.gaussian_filter(dark, (4.0, 7.0), mode="constant")
    amount = np.clip(ndi.zoom(amount, scale, order=1, grid_mode=True, mode="nearest"), 0.0, 1.0)
    amount = np.clip(amount / np.quantile(amount, 0.985), 0.0, 1.0)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    u = x / w
    grit = noise(h, w, 9, rng, 3)
    pores = noise(h, w, 4.5, rng, 2)        # the grain of the floor plate
    smudge = noise(h, w, (16, 34), rng, 4)
    patch = noise(h, w, 150, rng, 6)
    drag = noise(h, w, (5, 90), rng, 3)
    left = np.ones((h, w), np.float32)      # light left after all tracks
    for y0, y1, bend, width, share, slide in lanes:
        W = int(width * scale)
        strip = tread(w + 400, W, pitch * scale, rng)
        mid = (y0 + (y1 - y0) * u + bend * 4.0 * u * (1.0 - u)) * scale
        # the edges of the blocks crumble a little
        wob = (noise(h, w, 26, rng, 3) - 0.5) * 5.0
        across = y - mid + W / 2.0 + wob
        along = x + slide * scale + (y - mid) * (y1 - y0) / (w / scale) + wob[::-1]
        press = ndi.map_coordinates(strip, [across, along], order=1, mode="constant")
        inside = smooth(1.0 - np.abs(across / W - 0.5) * 2.0, -0.02, 0.10)
        have = np.clip(amount * share, 0.0, 1.0)
        # dirt comes off in flakes: thin parts of a track are full of gaps, not just paler
        cover = np.clip(have * 1.25 + 0.10, 0.0, 1.0) * smooth(have, 0.0, 0.12)
        gaps = 0.45 * patch + 0.30 * smudge + 0.25 * grit
        flakes = smooth(cover - (gaps - 0.12) * 1.05, -0.03, 0.10)
        # and the dirt never fills the pores of the metal
        flakes = flakes * (1.0 - 0.75 * smooth(pores - (0.70 + 0.22 * have * press), 0.0, 0.10))
        dirt = press * flakes * (0.40 + 0.62 * have) * (0.62 + 0.38 * smudge) * (0.86 + 0.14 * grit) * 1.12
        film = inside * have * 0.26 * (0.35 + 0.65 * drag) * (0.4 + 0.6 * smudge)     # dust between the blocks
        left *= 1.0 - np.clip(np.maximum(dirt, film), 0.0, 0.94)
    # color of the dirt: the original's, without its pixels
    weight = ndi.gaussian_filter(dark, 5.0) + 1e-3
    hue = np.stack([ndi.gaussian_filter((1.0 - old[..., c]), 5.0) / weight for c in range(3)], -1)
    hue = np.stack([ndi.zoom(hue[..., c], scale, order=1, grid_mode=True, mode="nearest") for c in range(3)], -1)
    rust = noise(h, w, 60, rng, 5)[..., None] * np.array([-0.13, -0.03, 0.05], np.float32)
    out = 1.0 - (1.0 - left[..., None]) * np.clip(hue + rust, 0.0, 1.06)
    # the picture must end in pure white, or its frame shows on the floor
    rim = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, h - 1 - y)) / (3.0 * scale)
    return np.clip(1.0 - (1.0 - out) * smooth(rim, 0.0, 1.0)[..., None], 0.0, 1.0)


# --- grime ---------------------------------------------------------------------------------------------------------

def grime(old, scale=8, ragged=1.0, flakes=0.5, seed=2):
    """dirt on a white ground. It stays where it was and as dark as it was; its edges and its inside are drawn at the
    new size. ragged: how far the edges wander, in pixels of the original; flakes: how much is chipped off.
    Not for dirt that ran down a wall: x4 suits those soft pictures better"""
    rng = np.random.default_rng(seed)
    h, w = old.shape[0] * scale, old.shape[1] * scale
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    wy, wx = (sum((noise(h, w, c * scale, rng, 4) - 0.5) * c * 0.75 for c in (2.5, 7.0)) for _ in range(2))
    at = [(y + 0.5) / scale - 0.5 + wy * ragged, (x + 0.5) / scale - 0.5 + wx * ragged]
    at[0] = np.clip(at[0], 0.0, old.shape[0] - 1.0)
    big = np.stack([ndi.map_coordinates(old[..., c], at, order=1, mode="grid-wrap") for c in range(3)], -1)
    dark = 1.0 - big.mean(-1)
    coarse, fine = noise(h, w, 3.0 * scale, rng, 5), noise(h, w, 5.0, rng, 2)
    # dirt lies in flakes and dots: where there is little, most of the wall is bare and the rest is darker
    share = np.clip(dark / max(float(np.quantile(dark, 0.98)), 0.05), 0.0, 1.0) ** 0.6
    keep = smooth(share * 1.15 + 0.1 - (0.7 * coarse + 0.3 * fine), -0.12, 0.12)
    look = 1.0 + flakes * (keep - 0.5) + 0.35 * flakes * (fine - 0.5) + 0.3 * flakes * (coarse - 0.5)
    # every area keeps the darkness it had
    size = (2.5 * scale, 2.5 * scale)
    before = ndi.gaussian_filter(dark, size, mode="wrap")
    after = ndi.gaussian_filter(dark * look, size, mode="wrap")
    look = look * np.clip((before + 1e-3) / (after + 1e-3), 0.5, 1.6)
    return np.clip(1.0 - (1.0 - big) * look[..., None], 0.0, 1.0)


PICTURES = {
    "textures/decals/skid": lambda old: tracks(old, SKID),
    "textures/decals/stain01": lambda old: grime(old, 8, flakes=0.9),
    "textures/decals/stain01b": lambda old: grime(old, 8, flakes=0.9),
    "textures/decals/dirty_frame": lambda old: grime(old, 8, flakes=0.8),
    "textures/decals/scorch": lambda old: grime(old, 8, ragged=0.7, flakes=0.7),
}
# the four tracks of the hangar floor
SKID = (
    (29.0, 74.0, 0.0, 31.0, 1.00, 0.0),
    (92.0, 23.0, 0.0, 31.0, 0.55, 40.0),
    (97.0, 71.0, 0.0, 31.0, 0.85, 90.0),
    (66.0, 104.0, 2.0, 31.0, 0.40, 140.0),
)


# the alphabets: the painted picture, the clean one the editor shows, black letters on white
ALPHABETS = (
    ("textures/decals/alphabet4_d", "textures/decals/alphabet4", False),
    ("textures/decals/alphabet4blk_d", "textures/decals/alphabet4", True),
    ("textures/decals/alphabet6_d", "textures/decals/alphabet6", False),
    ("textures/decals/alphabet6blk_d", "textures/decals/alphabet6", True),
)


def original(img, name):
    return img.load(img.leaf(name)).astype(np.float32) / 255.0


def draw(job):
    name, old, path = job
    new = PICTURES[name](old[..., :3])
    if old[..., 3].min() < 1.0:
        a = Image.fromarray(old[..., 3]).resize((new.shape[1], new.shape[0]), Image.BICUBIC)
        new = np.dstack([new, np.clip(np.asarray(a), 0.0, 1.0)])
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray((new * 255.0 + 0.5).astype(np.uint8)).save(path)
    return name, new.shape


def draw_letters(job):
    """one alphabet: the picture Doom 3 names and, for lit letters, the one with alpha that d3r.py names instead"""
    name, old, shape, dark, src = job
    old = old[..., :3]
    new = letters.paint(1.0 - old if dark else old, shape, noise, 5)
    out = {name: 1.0 - new if dark else new}
    if not dark:
        out[d3r.SET_DIR + name + "_c"] = d3r.added_decal(new)
    for rel, p in out.items():
        path = os.path.join(src, *rel.split("/")) + ".tga"
        os.makedirs(os.path.dirname(path), exist_ok=True)
        Image.fromarray((np.clip(p, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).save(path)
    return name, new.shape


def draw_paper(job):
    """color, ORM and normal map of one set of papers.py"""
    rel, src = job
    make, own_normal = papers.PAPERS[rel]
    s = make()
    h, w = s.height.shape
    small = np.asarray(Image.fromarray(s.height).resize((w // 4, h // 4), Image.BOX)) / 4.0
    ao = np.asarray(Image.fromarray(M.occlusion(small, 12.0, wrap=False).astype(np.float32)).resize((w, h), Image.BICUBIC))
    maps = {"_d": s.color, "_orm": np.dstack([ao, s.rough, s.metal])}
    if own_normal:
        maps["_n"] = M.normals_from_height(s.height) * 0.5 + 0.5
    for name in (rel,) + papers.SAME.get(rel, ()):
        for suffix, a in maps.items():
            path = os.path.join(src, *name.split("/")) + suffix + ".tga"
            os.makedirs(os.path.dirname(path), exist_ok=True)
            Image.fromarray((np.clip(a, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).save(path)
    return rel, s.color.shape


def list_new(src, more):
    """d3cache.py finds pictures through materials: a list of the new names that never gets into the pack"""
    path = os.path.join(src, "materials", LIST)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        for rel, (_, own_normal) in papers.PAPERS.items():
            for name in (rel,) + papers.SAME.get(rel, ()):
                bump = "\tbumpmap %s_n.tga\n" % name if own_normal else ""
                f.write("redraw/%s\n{\n\tdiffusemap %s_d.tga\n%s\tpbrMap %s_orm.tga\n}\n" % (name, name, bump, name))
        for name, _, dark in ALPHABETS:
            if not dark:
                more = more + [d3r.SET_DIR + name + "_c"]
        for name in more:
            f.write("redraw/%s\n{\n\ttranslucent\n\tdiffusemap %s.tga\n}\n" % (name, name))


LIST = "zz_redraw_list.mtr"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="the Doom 3 folder (the one with base in it)")
    ap.add_argument("--out", help="the file to write (default: <game>/D3R/zz_d3r_redraw.pk4)")
    ap.add_argument("--look", help="also save every new picture as .png in this folder, named as in the game")
    ap.add_argument("--add", help="a folder with more finished pictures (.tga) for the pack, named as in the game")
    ap.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1), help="pictures drawn at once, 1.5 GB of memory each")
    a = ap.parse_args()
    out = a.out or os.path.join(a.game, "D3R", "zz_d3r_redraw.pk4")
    fs = d3r.GameFS(a.game, ["base"])
    with tempfile.TemporaryDirectory() as work:
        src, cache = os.path.join(work, "files"), os.path.join(work, "cache")
        img = d3r.Images(fs, src)
        papers.get_fonts(os.path.join(work, "fonts"))
        todo = [(n, original(img, n), os.path.join(src, *n.split("/")) + ".tga") for n in PICTURES]
        with ProcessPoolExecutor(a.jobs) as pool:
            for name, shape in pool.map(draw, todo):
                print("%s: %d x %d" % (name, shape[1], shape[0]), flush=True)
            # the green channel leaves out the red lines between the letters
            jobs = [(n, original(img, n), original(img, shape)[..., 1], dark, src) for n, shape, dark in ALPHABETS]
            for name, shape in pool.map(draw_letters, jobs):
                print("%s: %d x %d" % (name, shape[1], shape[0]), flush=True)
        with ProcessPoolExecutor(a.jobs, initializer=papers.get_fonts, initargs=(os.path.join(work, "fonts"),)) as pool:
            for name, shape in pool.map(draw_paper, [(n, src) for n in papers.PAPERS]):
                print("%s: %d x %d" % (name, shape[1], shape[0]), flush=True)
        more = []
        if a.add:
            more = [os.path.relpath(p, a.add).replace("\\", "/")[:-4] for p in glob.glob(os.path.join(a.add, "**", "*.tga"), recursive=True)]
            shutil.copytree(a.add, src, dirs_exist_ok=True)
        list_new(src, more)
        if a.look:
            for d, _, names in os.walk(src):
                for n in names:
                    if n.endswith(".tga"):
                        to = os.path.join(a.look, os.path.relpath(d, src))
                        os.makedirs(to, exist_ok=True)
                        Image.open(os.path.join(d, n)).save(os.path.join(to, n[:-4] + ".png"), compress_level=1)
        loose = d3cache.build_cache(fs, src, cache, a.jobs)
        relief = d3r.relief_normals(src, os.path.join(work, "relief"), loose, a.jobs)
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_STORED) as z:
            for root, skip in ((src, loose), (cache, ())):
                for d, _, names in os.walk(root):
                    for n in sorted(names):
                        rel = os.path.relpath(os.path.join(d, n), root).replace("\\", "/")
                        if rel.lower() not in skip and n != LIST:
                            z.write(os.path.join(d, n), rel, zipfile.ZIP_STORED if n.endswith(".dds") else zipfile.ZIP_DEFLATED)
            for rel, p in relief:
                z.write(p, rel, zipfile.ZIP_DEFLATED)
        os.replace(out + ".part", out)
    print("wrote %s" % out)


if __name__ == "__main__":
    main()
