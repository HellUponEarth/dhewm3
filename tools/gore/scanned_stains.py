#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the pack with the stains 3D blood leaves on the floor, from two scanned blood stains of the Megascans library.

    python3 scanned_stains.py --scans DIR --out zz_d3r_blood_stains.pk4 [--sheet preview.png]

DIR holds the unpacked downloads "Blood Stain" shdwbbkc and sheadaac (4K, JPG). They are licensed to whoever got them from
Fab, so neither they nor the pack belong in Git, and the pack is not under the license of the mod.

A scan is a sheet of paper with many drops on it. CUTS says which of them become a picture of their own. Only the outlines
come from the scan: its blood has dried (roughness 0.4 to 0.5, no height in the normal map), and the game's is fresh. So the
thickness, the round edge and the mirror are worked out from the outline, as tools/d3r/blood.py does for the levels.
The game reads thickness in the color and coverage in the alpha of *_d, see decalTransmittance in docs/Remaster.md.
"""
import argparse
import glob
import io
import os
import zipfile

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

Image.MAX_IMAGE_PIXELS = None

COVER = 0.2         # of a picture is blood, as in the drawn stains, so the same size of stain leaves as much of it
SCAN = 4096

# name, scan, middle, size of the square (0 = by COVER), size of the picture. In pixels of a 2048 scan.
CUTS = [
    ("drop1", "shdwbbkc", (714, 205), 0, 512),
    ("drop2", "shdwbbkc", (881, 1905), 0, 512),
    ("drop3", "shdwbbkc", (1153, 192), 0, 512),
    ("drop4", "shdwbbkc", (1508, 1224), 0, 512),
    ("drop5", "shdwbbkc", (1448, 689), 0, 512),
    ("drop6", "shdwbbkc", (1716, 697), 0, 512),
    ("drop7", "shdwbbkc", (741, 1389), 0, 512),
    ("floor1", "sheadaac", (1000, 1170), 800, 1024),
    ("floor2", "shdwbbkc", (511, 1443), 420, 1024),
    ("floor3", "sheadaac", (678, 1896), 0, 1024),
    ("floor4", "shdwbbkc", (850, 1440), 560, 1024),
]

MATERIAL = """d3remaster/gore/{kind}ground/splat_{name}
{{
	qer_editorimage textures/d3remaster/gore/ground_{name}_d.tga
	nonsolid
	noimpact
	DECAL_MACRO
	noShadows
	decalInfo 600 10 ( 1 1 1 1 ) ( 0 0 0 0 )
	pbrParms 0.05 0
	decalTransmittance {light} 1.0
	decalThickness 2.0						// diffusemap rgb 1 = 2 mm of blood; its alpha is the coverage
	{{
		blend diffusemap
		map textures/d3remaster/gore/ground_{name}_d.tga clamp
		vertexColor
	}}
	{{
		blend bumpmap
		map textures/d3remaster/gore/ground_{name}_n.tga clamp
	}}
	{{
		blend specularmap
		map textures/d3remaster/gore/wet_s.tga
	}}
}}
"""


def smooth(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def load(folder, scan, kind):
    found = glob.glob(os.path.join(folder, "**", "*%s*_%s.jpg" % (scan, kind)), recursive=True)
    if not found:
        raise SystemExit("no %s picture of the scan %s in %s" % (kind, scan, folder))
    picture = Image.open(found[0]).convert("L")
    if picture.size != (SCAN, SCAN):
        raise SystemExit("%s is %dx%d, not %d" % ((found[0],) + picture.size + (SCAN,)))
    return np.asarray(picture, np.float32) / 255


def cut(opacity, middle, size):
    """The square around a stain, without the neighbours that reach over its edge."""
    x, y = (2 * c for c in middle)
    size = 2 * size
    if not size:
        labels, _ = ndi.label(ndi.binary_dilation(opacity > 0.5, iterations=6))
        near = labels[max(0, y - 60):y + 60, max(0, x - 60):x + 60]
        label = np.bincount(near[near > 0]).argmax()
        stain = labels == label
        box = ndi.find_objects(stain.astype(np.int32))[0]
        area = (stain & (opacity > 0.5)).sum()
        size = int(max((area / COVER) ** 0.5, 1.12 * max(s.stop - s.start for s in box)))
        y, x = ((s.start + s.stop) // 2 for s in box)
    half = size // 2
    a = np.pad(opacity, half)[y:y + 2 * half, x:x + 2 * half]
    labels, count = ndi.label(ndi.binary_dilation(a > 0.2, iterations=2))
    edge = np.unique(np.concatenate([labels[0], labels[-1], labels[:, 0], labels[:, -1]]))
    return np.where(np.isin(labels, edge[edge > 0]), 0, a)


def surface(a):
    """Fresh blood within an outline: thickness, coverage and normal."""
    size = a.shape[0]
    # the scan's paper shows through the blood as grain
    a = ndi.gaussian_filter(a, size / 700)
    inside = ndi.binary_fill_holes(a > 0.45) & (ndi.gaussian_filter(a, size / 300) > 0.3)
    coverage = np.maximum(smooth(a, 0.25, 0.6), ndi.gaussian_filter(inside.astype(np.float32), 0.8) * inside)
    dist = ndi.distance_transform_edt(inside).astype(np.float32)
    rim = size * 0.028
    height = np.sqrt(np.clip(1 - (1 - np.clip(dist / rim, 0, 1)) ** 2, 0, 1))
    small = np.clip(ndi.gaussian_filter(np.clip(dist / rim, 0, 1), rim * 0.7) * 1.6, 0.35, 1)
    height = ndi.gaussian_filter(height * (0.45 + 0.55 * small), size / 500)
    level = ndi.gaussian_filter(height * rim * 0.3, size / 400)
    gy, gx = np.gradient(level)
    keep = smooth(np.hypot(gx, gy), 0.02, 0.08)     # compression would make steps of less, and steps show in a mirror
    n = np.dstack([-gx * keep, -gy * keep, np.ones_like(gx)])
    return np.clip(height, 0, 1), coverage, n / np.linalg.norm(n, axis=2, keepdims=True)


def tga(a):
    data = io.BytesIO()
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)).save(data, "TGA")
    return data.getvalue()


def main():
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("--scans", required=True)
    args.add_argument("--out", required=True)
    args.add_argument("--sheet")
    args = args.parse_args()

    scans = {}
    files = {}
    materials = "// Stains of 3D blood on the floor, made by tools/gore/scanned_stains.py. The shapes are Megascans blood stains, licensed\n" \
        "// to the person who made this pack: not part of the mod's own license.\n"
    shown = []
    for name, scan, middle, size, pixels in CUTS:
        if scan not in scans:
            scans[scan] = load(args.scans, scan, "Opacity")
        a = cut(scans[scan], middle, size)
        a = np.asarray(Image.fromarray(a).resize((pixels, pixels), Image.LANCZOS))
        thickness, coverage, normal = surface(a)
        border = np.concatenate([coverage[0], coverage[-1], coverage[:, 0], coverage[:, -1]])
        assert border.max() < 0.02, name + " is cut off"
        print("%-7s %4d px, %.0f %% blood" % (name, pixels, 100 * coverage.mean()))
        files["textures/d3remaster/gore/ground_%s_d.tga" % name] = tga(np.dstack([thickness] * 3 + [coverage]))
        files["textures/d3remaster/gore/ground_%s_n.tga" % name] = tga(normal * 0.5 + 0.5)
        for kind, light in (("", "0.644 0.003 0.005"), ("green/", "0.005 0.644 0.003")):
            materials += MATERIAL.format(kind=kind, name=name, light=light)
        shown.append(np.hstack([coverage, thickness, normal[..., 0] * 0.5 + 0.5]))
    files["materials/zz_d3r_blood_stains.mtr"] = materials.encode()
    with zipfile.ZipFile(args.out, "w", zipfile.ZIP_DEFLATED) as pack:
        for name in sorted(files):
            pack.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), files[name], zipfile.ZIP_DEFLATED)
    if args.sheet:
        tiles = [np.asarray(Image.fromarray((np.clip(s, 0, 1) * 255).astype(np.uint8)).resize((480, 160))) for s in shown]
        Image.fromarray(np.vstack([np.hstack(tiles[i:i + 4]) for i in range(0, len(tiles), 4)])).save(args.sheet)


if __name__ == "__main__":
    main()
