#!/usr/bin/env python3
"""Makes the textures of the wound detail (g_carveBlood, g_carveDetail; neo/renderer/CarveMesh.cpp).

    python3 make_wound_textures.py [output folder]

Everything is generated from noise, no source pictures. Needs numpy and Pillow.

wound_blood_d.tga  four splashes. Each fills a circle in its quarter whose middle is the hole: the engine maps
                   the distance from the hole to the radius, so the outside of the circle has to be empty.
                   rgb = thickness (1 = decalThickness mm), alpha = coverage, like the other wet blood.
wound_blood_n.tga  their normal map (green down, as the engine reads it)
wound_bone_d.jpg   bloody bone, u along the bone, v around it; tiles in both directions
wound_bone_local.jpg
"""
import os
import sys

import numpy as np
from PIL import Image


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def blur(a, radius):
    x = np.arange(-int(radius * 3), int(radius * 3) + 1)
    k = np.exp(-0.5 * (x / radius) ** 2)
    k /= k.sum()
    for axis in (0, 1):
        a = np.apply_along_axis(lambda row: np.convolve(row, k, "same"), axis, a)
    return a


def tile_noise(rng, h, w, ch, cw):
    """smooth noise that tiles, 0..1"""
    g = rng.random((ch, cw))
    y, x = np.arange(h) * ch / h, np.arange(w) * cw / w
    y0, x0 = y.astype(int), x.astype(int)
    fy, fx = (y - y0)[:, None], (x - x0)[None, :]
    fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    y1, x1 = (y0 + 1) % ch, (x0 + 1) % cw
    top = g[np.ix_(y0, x0)] * (1 - fx) + g[np.ix_(y0, x1)] * fx
    low = g[np.ix_(y1, x0)] * (1 - fx) + g[np.ix_(y1, x1)] * fx
    return top * (1 - fy) + low * fy


def fractal(rng, h, w, ch, cw, octaves=5):
    total, amp, out = 0.0, 1.0, np.zeros((h, w))
    for _ in range(octaves):
        if ch > h or cw > w:
            break
        out += amp * tile_noise(rng, h, w, ch, cw)
        total += amp
        amp *= 0.5
        ch, cw = ch * 2, cw * 2
    return out / total


def normals(height, strength):
    dy, dx = np.gradient(height)
    n = np.dstack((-dx * strength, -dy * strength, np.ones_like(height)))
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return np.clip(n * 127.5 + 127.5, 0, 255).astype(np.uint8)


def splash(seed, size):
    """thickness of one splash; the hole takes about the inner third of the radius away"""
    rng = np.random.default_rng(seed)
    axis = (np.arange(size) + 0.5) / size * 2.0 - 1.0
    x, y = np.meshgrid(axis, axis)
    rho, theta = np.hypot(x, y), np.arctan2(y, x)
    noise = fractal(rng, size, size, 8, 8)
    t = np.zeros((size, size))

    # soaked skin next to the hole, with fingers
    ring = np.zeros_like(rho)
    for k, amp in ((1, .07), (2, .05), (3, .05), (5, .04), (9, .035), (17, .03), (29, .025)):
        ring += amp * np.sin(k * theta + rng.uniform(0, 6.28))
    edge = 0.47 + ring + 0.32 * (noise - 0.5)
    t = np.maximum(t, smooth(0.0, 0.035, edge - rho) * (0.65 + 0.35 * noise))

    # streaks thrown outwards: thin, ending in a drop
    for _ in range(46):
        a = rng.uniform(-np.pi, np.pi)
        end = min(0.93, 0.5 + abs(rng.normal(0, 0.2)))
        width = rng.uniform(0.004, 0.014)
        u = x * np.cos(a) + y * np.sin(a)
        v = -x * np.sin(a) + y * np.cos(a) + 0.02 * np.sin(u * rng.uniform(4, 11) + a)
        w = width * (0.45 + 0.55 * smooth(end, 0.3, u))
        line = smooth(w, w * 0.45, np.abs(v)) * (u > 0.3) * (u < end)
        line *= smooth(0.28, 0.5, tile_noise(rng, size, size, 24, 24) + 0.35 * (u < end * 0.75))
        drop = smooth(1.0, 0.7, np.hypot((u - end) / (width * 2.4), v / (width * 1.35)))
        t = np.maximum(t, np.maximum(line * 0.7, drop))

    # drops, longer the farther they flew
    def drops(num, small, large, spread, start):
        nonlocal t
        for _ in range(num):
            r = start + abs(rng.normal(0, spread))
            a = rng.uniform(-np.pi, np.pi)
            s = rng.uniform(small, large) * (1.15 - 0.6 * r)
            if r + s * 2.5 > 0.97:
                continue
            cx, cy = r * np.cos(a), r * np.sin(a)
            reach = s * 3.2
            x0, x1 = [int(np.clip((c + 1) * size / 2, 0, size)) for c in (cx - reach, cx + reach)]
            y0, y1 = [int(np.clip((c + 1) * size / 2, 0, size)) for c in (cy - reach, cy + reach)]
            if x1 <= x0 or y1 <= y0:
                continue
            px, py = x[y0:y1, x0:x1] - cx, y[y0:y1, x0:x1] - cy
            u, v = px * np.cos(a) + py * np.sin(a), -px * np.sin(a) + py * np.cos(a)
            wobble = 1.0 + 0.16 * np.sin(3 * np.arctan2(v, u) + a * 7) + 0.1 * np.sin(5 * np.arctan2(v, u) + a * 3)
            d = np.hypot(u / rng.uniform(1.0, 2.2), v) / (s * wobble)
            t[y0:y1, x0:x1] = np.maximum(t[y0:y1, x0:x1], smooth(1.0, 0.72, d) * rng.uniform(0.6, 1.0))

    drops(26, 0.03, 0.075, 0.13, 0.42)
    drops(150, 0.010, 0.030, 0.2, 0.4)
    drops(700, 0.003, 0.009, 0.25, 0.38)
    return t * smooth(0.985, 0.93, rho)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                             "../../../mods/d3remaster/textures/d3remaster/gore")
    cell = 512
    # drawn at twice the size: the smallest drops are a pixel wide
    quarters = []
    for seed in (11, 23, 37, 58):
        big = splash(seed, cell * 2)
        quarters.append(big.reshape(cell, 2, cell, 2).mean(axis=(1, 3)))
    t = np.vstack((np.hstack(quarters[0:2]), np.hstack(quarters[2:4])))
    alpha = smooth(0.12, 0.5, t)
    thick = np.where(alpha > 0.0, 0.55 + 0.45 * smooth(0.3, 1.0, blur(t, 2.0)), 0.55)
    rgba = np.dstack((thick, thick, thick, alpha))
    Image.fromarray((rgba * 255.0 + 0.5).astype(np.uint8), "RGBA").save(os.path.join(out, "wound_blood_d.tga"))
    height = blur(t, 1.2) + 0.6 * blur(t, 4.0)
    Image.fromarray(normals(height, 2.6), "RGB").save(os.path.join(out, "wound_blood_n.tga"))

    # bone: ivory, stained by blood that collects in the grooves along it
    rng = np.random.default_rng(5)
    h, w = 256, 512
    grain = fractal(rng, h, w, 32, 6)
    pits = fractal(rng, h, w, 32, 64, 3)
    stain = fractal(rng, h, w, 4, 6)
    ivory = np.array([206, 184, 146]) / 255.0
    brown = np.array([124, 70, 44]) / 255.0
    blood = np.array([92, 7, 5]) / 255.0
    c = ivory * (0.72 + 0.36 * grain[..., None])
    k = smooth(0.42, 0.66, 0.6 * grain + 0.4 * stain)[..., None] * 0.55
    c = c * (1 - k) + brown * k
    k = smooth(0.47, 0.60, 0.72 * stain + 0.28 * pits)[..., None] * 0.92
    c = c * (1 - k) + blood * k
    c = np.clip(c * (0.85 + 0.3 * pits[..., None]), 0, 1)
    Image.fromarray((c * 255).astype(np.uint8), "RGB").save(os.path.join(out, "wound_bone_d.jpg"), quality=92)
    Image.fromarray(normals(grain * 3.0 + pits * 2.0, 2.2), "RGB").save(os.path.join(out, "wound_bone_local.jpg"), quality=92)


if __name__ == "__main__":
    main()
