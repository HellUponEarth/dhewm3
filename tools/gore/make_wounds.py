#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Paints the wounds of the weapons (neo/game/Wounds.cpp) for the gore pack: the charred inside of a plasma hole and
the decals on the skin around a hole. Everything is computed here, no picture is used, so the result is our own art
(CC BY-NC-SA 4.0).

    python3 tools/gore/make_wounds.py mods/d3remaster/textures/d3remaster/gore

A rim decal is mapped by the distance from the middle of the hole: HOLE is where the edge of the hole is in the picture,
1 / (2 * rimSize) of woundLooks in Wounds.cpp. Alpha is the coverage and has to be 0 at the border of the picture.
Normal maps have green pointing down the picture, which is what the engine reads."""
import sys
import numpy as np
from PIL import Image

SIZE = 512
rng = np.random.default_rng(13)
V, U = np.mgrid[0:SIZE, 0:SIZE] / SIZE


def noise(freq, octaves=4, seed=0):
    """tileable, about -1 to 1"""
    r = np.random.default_rng(seed)
    out, amp = np.zeros((SIZE, SIZE)), 1.0
    for _ in range(octaves):
        g = r.uniform(-1, 1, (freq, freq))
        x, y = U * freq, V * freq
        i, j = x.astype(int), y.astype(int)
        s, t = x - i, y - j
        s, t = s * s * (3 - 2 * s), t * t * (3 - 2 * t)
        i1, j1 = (i + 1) % freq, (j + 1) % freq
        out += amp * ((g[j, i] * (1 - s) + g[j, i1] * s) * (1 - t) + (g[j1, i] * (1 - s) + g[j1, i1] * s) * t)
        freq, amp = freq * 2, amp * 0.5
    return out / 1.4


def cells(num, seed):
    """tileable Voronoi: distance to the nearest point, and to the border between two cells"""
    p = np.random.default_rng(seed).uniform(0, 1, (num, 2))
    f1, f2 = np.full((SIZE, SIZE), 9.0), np.full((SIZE, SIZE), 9.0)
    for x, y in p:
        dx, dy = np.abs(U - x), np.abs(V - y)
        d = np.hypot(np.minimum(dx, 1 - dx), np.minimum(dy, 1 - dy))
        f2 = np.where(d < f1, f1, np.minimum(f2, d))
        f1 = np.minimum(f1, d)
    return f1, f2 - f1


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return np.asarray(a) * (1 - t[..., None]) + np.asarray(b) * t[..., None]


def save(path, rgb, alpha=None):
    a = np.clip(rgb, 0, 1)
    if alpha is not None:
        a = np.dstack([a, np.clip(alpha, 0, 1)])
    Image.fromarray((a * 255 + 0.5).astype(np.uint8)).save(path)


def normals(path, height, strength):
    """height in pixels of the picture"""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5 * strength
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5 * strength
    n = np.dstack([-dx, -dy, np.ones_like(dx)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    save(path, n * 0.5 + 0.5)


def dome(x, y, r):
    """a round bump of height 1"""
    d = np.hypot(U - x, V - y) / r
    return np.sqrt(np.clip(1 - d * d, 0, 1))


def main(out):
    R = np.hypot(U - 0.5, V - 0.5)
    A = np.arctan2(V - 0.5, U - 0.5)

    # charred flesh: a black crust, split open, dark raw meat in the cracks. Nothing glows.
    _, edge = cells(70, 1)
    _, fine = cells(420, 2)
    crack = 1 - step(0.004, 0.022, edge + 0.006 * noise(24, 3, 3))
    small = 1 - step(0.001, 0.007, fine)
    lump = noise(12, 5, 4)
    col = mix([0.022, 0.017, 0.015], [0.075, 0.06, 0.052], np.clip(lump * 0.5 + 0.5, 0, 1) ** 2)
    ash = step(0.55, 1.0, noise(48, 3, 5))
    col = mix(col, [0.16, 0.145, 0.135], ash * 0.5)
    col = mix(col, [0.17, 0.028, 0.018], crack)
    col = mix(col, [0.02, 0.012, 0.01], small * 0.6 * (1 - crack))
    save(out + '/wound_char_d.tga', col)
    normals(out + '/wound_char_n.tga', -crack * 7 - small * 1.6 + lump * 5, 0.8)

    # burnt skin around it: black at the edge, then raw, then blisters that thin out
    hole, wob = 0.25, 0.022 * noise(8, 4, 11)
    r = R + wob
    col = mix([0.028, 0.02, 0.017], [0.2, 0.045, 0.028], step(hole + 0.02, hole + 0.085, r))
    col = mix(col, [0.33, 0.12, 0.075], step(hole + 0.1, hole + 0.19, r) * 0.7)
    col *= (1 + 0.35 * noise(32, 4, 12))[..., None]
    alpha = 1 - step(hole + 0.07, hole + 0.17, r)
    height = noise(20, 5, 13) * 2.0 * alpha
    crust = (1 - step(0.002, 0.012, edge)) * (1 - step(hole + 0.03, hole + 0.1, r))
    col = mix(col, [0.2, 0.03, 0.02], crust)
    height -= crust * 5
    for _ in range(130):
        d = hole + 0.045 + 0.16 * rng.beta(1.4, 2.2)
        a, size = rng.uniform(0, 2 * np.pi), rng.uniform(0.005, 0.02) * (1.25 - (d - hole) * 2)
        x, y = 0.5 + np.cos(a) * d, 0.5 + np.sin(a) * d
        if d + size > 0.485:
            continue
        b = dome(x, y, size)
        inside = step(0.0, 0.45, b)
        if rng.uniform() < 0.3:                 # burst: a raw spot with a rim of skin
            col = mix(col, [0.24, 0.035, 0.025], inside)
            height += (step(0, 0.3, b) - 1.6 * step(0.3, 0.6, b)) * size * 90
        else:                                   # full of water, the skin over it is pale and thin
            col = mix(col, [0.42, 0.2, 0.13], inside * 0.8)
            col = mix(col, [0.2, 0.05, 0.035], inside * (1 - step(0.2, 0.75, b)) * 0.7)
            height += b * size * 220
        alpha = np.maximum(alpha, step(0, 0.3, b))
    save(out + '/rim_char_d.tga', col, alpha * (1 - step(0.475, 0.495, R)))
    normals(out + '/rim_char_n.tga', height, 0.9)

    # shotgun: single pellets that hit beside the hole, and skin ripped outward at its edge
    hole = 1 / 3.8
    col = np.ones((SIZE, SIZE, 3)) * [0.13, 0.022, 0.018]
    tear = step(0.15, 0.75, noise(1, 1, 0) + 0.9 * np.sin(A * 17 + 3 * noise(5, 2, 21)) + 0.5 * noise(16, 3, 22))
    alpha = tear * (1 - step(hole + 0.01, hole + 0.075, R + 0.015 * noise(12, 3, 23)))
    height = -alpha * 5
    for _ in range(46):
        d, a, size = hole + 0.035 + 0.165 * rng.uniform() ** 1.3, rng.uniform(0, 2 * np.pi), rng.uniform(0.007, 0.015)
        if d + size * 2 > 0.485:
            continue
        x, y = 0.5 + np.cos(a) * d, 0.5 + np.sin(a) * d
        dist = np.hypot(U - x, V - y) * (1 + 0.3 * noise(40, 2, 24)) / size
        pit, lip = 1 - step(0.55, 0.95, dist), 1 - step(1.0, 2.0, dist)
        col = mix(col, [0.17, 0.035, 0.028], lip)
        col = mix(col, [0.018, 0.005, 0.004], pit)
        alpha = np.maximum(alpha, lip * 0.75)
        alpha = np.maximum(alpha, pit)
        height += (lip * (1 - pit) * 3.2 - pit * 5) * size * 70
    save(out + '/rim_shot_d.tga', col, alpha)
    normals(out + '/rim_shot_n.tga', height, 0.9)

    # explosion: soot blown outward in streaks, cuts of splinters
    hole = 0.25
    ray = 0.5 + 0.5 * np.sin(A * 23 + 4 * noise(6, 3, 31)) * np.cos(A * 7 + 1.3)
    reach = hole + 0.06 + 0.15 * ray * (0.7 + 0.5 * noise(10, 3, 32))
    alpha = (1 - step(reach - 0.06, reach + 0.03, R)) * (0.86 + 0.14 * noise(40, 3, 33))
    alpha = np.clip(alpha, 0, 1) * (1 - step(0.44, 0.49, R))
    col = mix([0.02, 0.015, 0.013], [0.1, 0.045, 0.035], step(hole + 0.01, hole + 0.14, R))
    height = noise(28, 4, 34) * 1.6 * alpha
    for _ in range(24):
        d, a, l, w = hole + rng.uniform(0.03, 0.17), rng.uniform(0, 2 * np.pi), rng.uniform(0.012, 0.035), rng.uniform(0.002, 0.005)
        t = a + rng.normal() * 0.4
        x, y = U - 0.5 - np.cos(a) * d, V - 0.5 - np.sin(a) * d
        along, across = x * np.cos(t) + y * np.sin(t), -x * np.sin(t) + y * np.cos(t)
        cut = 1 - step(0.5, 1.0, np.hypot(along / l, across / w))
        col = mix(col, [0.2, 0.025, 0.018], cut)
        alpha = np.maximum(alpha, cut)
        height -= cut * 3.5
    save(out + '/rim_scorch_d.tga', col, alpha)
    normals(out + '/rim_scorch_n.tga', height, 0.9)

    # fists and the flashlight: blood under the skin
    hole = 1 / 3.6
    r = R + 0.035 * noise(6, 4, 41)
    col = mix([0.2, 0.025, 0.035], [0.13, 0.05, 0.1], step(hole, hole + 0.13, r))
    alpha = (1 - step(hole - 0.01, hole + 0.18, r)) * (0.72 + 0.28 * noise(30, 4, 42)) * (1 - step(0.45, 0.49, R))
    save(out + '/rim_bruise_d.tga', col, np.clip(alpha, 0, 1) * 0.8)
    normals(out + '/rim_bruise_n.tga', noise(16, 4, 43) * 1.2, 0.6)


if __name__ == '__main__':
    main(sys.argv[1])
