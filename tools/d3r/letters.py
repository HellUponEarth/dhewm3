"""
letters.py - the alphabets the mappers painted signs with (door numbers, pipe numbers, warnings), sharp at any size.

Doom 3 has them as 8 x 8 letters of 32 pixels. The soft edge pixels still say where each outline ran, to a fraction of
a pixel, so outline() finds the lines and corners again and fills them at 8 times the size: same letters, same places.
The worn paint is new. redraw.py puts the result into its pack.
"""

import contourpy
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi

SCALE = 8


def simplify(p, tolerance):
    """Douglas-Peucker: the fewest points that stay within tolerance of the line p"""
    keep = np.zeros(len(p), bool)
    keep[[0, -1]] = True
    stack = [(0, len(p) - 1)]
    while stack:
        a, b = stack.pop()
        if b - a < 2:
            continue
        d = p[b] - p[a]
        q = p[a + 1:b] - p[a]
        n = np.hypot(*d)
        dist = np.abs(d[0] * q[:, 1] - d[1] * q[:, 0]) / n if n > 1e-6 else np.hypot(q[:, 0], q[:, 1])
        k = int(dist.argmax())
        if dist[k] > tolerance:
            k += a + 1
            keep[k] = True
            stack += [(a, k), (k, b)]
    return p[keep]


def corners(p, cut=1.3, side=1.6):
    """a pixel grid cuts corners off: a short piece between two long sides goes, and the sides meet again"""
    p = [np.asarray(v) for v in p]
    k = 0
    while k < len(p) and len(p) > 4:
        n = len(p)
        a, b, c, d = p[k - 1], p[k], p[(k + 1) % n], p[(k + 2) % n]
        u, v = b - a, c - d
        lu, lv = np.hypot(*u), np.hypot(*v)
        cross = u[0] * v[1] - u[1] * v[0]
        if np.hypot(*(c - b)) < cut and lu > side and lv > side and abs(cross) > 0.55 * lu * lv:
            w = c - b
            t = (w[0] * v[1] - w[1] * v[0]) / cross
            x = b + u * t
            if t > 0.0 and np.hypot(*(x - b)) < 1.2 and np.hypot(*(x - c)) < 1.2:
                p[k] = x
                del p[(k + 1) % n]
                k = max(0, k - 2)
                continue
        k += 1
    return np.array(p)


def straighten(p, off=0.4, side=3.0):
    """long sides that are almost upright or level become exactly that"""
    p = p.copy()
    for axis in (0, 1):
        for k in range(len(p)):
            a, b = p[k - 1], p[k]
            if abs(a[axis] - b[axis]) < off and abs(a[1 - axis] - b[1 - axis]) > side:
                p[k - 1, axis] = p[k, axis] = (a[axis] + b[axis]) / 2.0
    return p


def soften(p, rounds=3):
    """the bends of a curve become round; real corners (more than 60 degrees) stay"""
    for _ in range(rounds):
        out = []
        for k in range(len(p)):
            a, b, c = p[k - 1], p[k], p[(k + 1) % len(p)]
            u, v = b - a, c - b
            lu, lv = max(1e-6, np.hypot(*u)), max(1e-6, np.hypot(*v))
            if np.dot(u, v) / (lu * lv) < 0.5:
                out.append(b)
            else:
                out += [b - u * min(0.25, 0.9 / lu), b + v * min(0.25, 0.9 / lv)]
        p = np.array(out)
    return p


def outline(shape, scale=SCALE, tolerance=0.2):
    """shape: 0..1 with soft edges. The same shape with clean lines, scale times the size"""
    h, w = shape.shape
    lines = contourpy.contour_generator(z=np.pad(shape, 1)).lines(0.5)
    big = Image.new("L", (w * scale * 2, h * scale * 2))
    pen = ImageDraw.Draw(big)
    found = []
    for p in lines:
        x, y = p[:, 0], p[:, 1]
        area = 0.5 * float(np.sum(x[:-1] * y[1:] - x[1:] * y[:-1]))
        if abs(area) < 0.6:
            continue
        # start at a corner of the box, or the first point would stay where no corner is
        ring = p[:-1]
        ring = np.roll(ring, -int((ring[:, 0] + ring[:, 1]).argmin()), 0)
        found.append((abs(area), area, soften(straighten(corners(simplify(np.vstack([ring, ring[:1]]), tolerance)[:-1])))))
    outer = np.sign(max(found, key=lambda f: f[0])[1])
    for _, area, ring in sorted(found, key=lambda f: -f[0]):
        # - 0.5: contours count from pixel centers, and the pad moved everything by one
        at = (ring - 0.5) * scale * 2 - 0.5
        pen.polygon([tuple(v) for v in at], fill=255 if np.sign(area) == outer else 0)
    return np.asarray(big.resize((w * scale, h * scale), Image.BOX)).astype(np.float32) / 255.0


def paint(old, shape, noise, seed, wear=0.07):
    """old: the letters on black, shape: their clean outlines at the old size. Worn paint, as bright as the old one"""
    rng = np.random.default_rng(seed)
    m = outline(shape)
    h, w = m.shape
    bright = old.max(-1)
    solid = shape > 0.95
    # the gaps a stencil's bridge left: rows of a letter without paint
    gap = ndi.binary_opening(solid & (bright < 0.08), np.ones((1, 3)))
    m = m * (1.0 - np.asarray(Image.fromarray(ndi.binary_dilation(gap, np.ones((1, 3))).astype(np.uint8) * 255).resize((w, h), Image.NEAREST)) / 255.0)

    inside = ndi.distance_transform_edt(m > 0.5) / SCALE
    fine, spots, cloud = noise(h, w, 9, rng, 3), noise(h, w, 26, rng, 4), noise(h, w, 260, rng, 4)
    # paint goes first at the edges and in worn areas
    worn = wear * (0.35 + 1.3 * cloud) * (1.0 + 1.2 * np.exp(-inside / 0.5))
    left = 1.0 - np.clip((worn - (0.72 * spots + 0.28 * fine)) / 0.05 + 0.5, 0.0, 1.0)
    tone = 0.90 + 0.13 * cloud + 0.07 * fine
    cover = m * left

    color = np.median(old[solid & (bright > 0.1)], 0)
    new = color * tone[..., None] * cover[..., None]
    new *= old[solid].sum() / max(1e-6, float(new[np.kron(solid, np.ones((SCALE, SCALE), bool))].sum()) / SCALE ** 2)
    return np.clip(new, 0.0, 1.0)
