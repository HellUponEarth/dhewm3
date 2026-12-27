# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
# The shapes and colours of the organs, as signed distance fields. Everything is computed here: no scans, no photos,
# no game data, so the result is ours to distribute (CC BY-NC-SA 4.0 like the rest of the mod content).
#
# To add an organ: write a function that returns an Organ and put it in ORGANS at the end of the file.
# Units are the game's: one unit is about an inch. The shapes are about a third bigger than life, or nobody would
# recognise them on the floor from eye height.
import numpy as np
from scipy import ndimage, sparse
from scipy.sparse import csgraph
from scipy.spatial import cKDTree

SKIP = 1e3


def smin(a, b, k):
    """union of two shapes with a soft seam of width k"""
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def smax(a, b, k):
    return -smin(-a, -b, k)


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def ellipsoid(p, c, r, rot=None):
    q = p - np.float32(c)
    if rot is not None:
        q = q @ rot
    r = np.float32(r)
    k0 = np.linalg.norm(q / r, axis=-1)
    k1 = np.linalg.norm(q / (r * r), axis=-1)
    return k0 * (k0 - 1) / np.maximum(k1, 1e-6)


def turn(yaw=0, pitch=0, roll=0):
    """columns are the axes of the turned shape"""
    y, p, r = np.radians([yaw, pitch, roll])
    cz, sz, cy, sy, cx, sx = np.cos(y), np.sin(y), np.cos(p), np.sin(p), np.cos(r), np.sin(r)
    m = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]) \
        @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    return m.astype('f4')


def curve(points, n=48):
    """a smooth line through points; every point is x y z radius"""
    pts = np.array(points, 'f8')
    pts = np.vstack([2 * pts[0] - pts[1], pts, 2 * pts[-1] - pts[-2]])
    out = []
    segs = len(pts) - 3
    for t in np.linspace(0, segs, n):
        i = min(int(t), segs - 1)
        f = t - i
        a, b, c, d = pts[i:i + 4]
        out.append(0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f * f + (3 * b - a - 3 * c + d) * f ** 3))
    return np.float32(out)


def tube(p, line, grow=0.0):
    """round tube along a curve(), its radius changes along the way"""
    best = np.full(p.shape[:-1], SKIP, 'f4')
    for a, b in zip(line, line[1:]):
        ab = b[:3] - a[:3]
        t = np.clip(((p - a[:3]) @ ab) / max(ab @ ab, 1e-9), 0, 1)
        d = np.linalg.norm(p - a[:3] - t[..., None] * ab, axis=-1) - (a[3] + (b[3] - a[3]) * t) - grow
        np.minimum(best, d, out=best)
    return best


def torn_tube(p, line, wall, rag, end=-1):
    """a tube with a hollow, ragged end: how a vessel looks that was ripped off. end = -1 the last point, 0 the first"""
    d = tube(p, line)
    a, b = (line[-1], line[-2]) if end else (line[0], line[1])
    out = (a - b)[:3] / np.linalg.norm((a - b)[:3])
    along = (p - a[:3]) @ out
    aside = np.linalg.norm(p - a[:3] - along[..., None] * out, axis=-1)
    d = smax(d, along + rag - np.maximum(aside - a[3] * 1.8, 0) * 3, 0.08)      # cut here only, and not straight
    core = aside - (a[3] - wall)
    return smax(d, -np.maximum(core, -along - a[3] * 2.2), 0.05)


class Noise:
    """soft random values in space, all of one size: size is about the distance from one bump to the next"""

    def __init__(self, seed):
        self.rng = np.random.default_rng(seed)

    def __call__(self, p, size, stretch=(1, 1, 1)):
        n = 64
        v = self.rng.standard_normal((n, n, n)).astype('f4')
        v = ndimage.gaussian_filter(v, 1.6, mode='wrap') - ndimage.gaussian_filter(v, 3.2, mode='wrap')
        v /= v.std()
        q = p.reshape(-1, 3) / (np.float32(stretch) * size) * 8.0
        return ndimage.map_coordinates(v, q.T, order=1, mode='grid-wrap').reshape(p.shape[:-1])


def cells(p, count, seed, box):
    """distance to the border between random cells, and a random number for each cell"""
    rng = np.random.default_rng(seed)
    c = rng.uniform(box[0], box[1], (count, 3))
    d, i = cKDTree(c).query(p.reshape(-1, 3), k=2, workers=-1)
    edge = (d[:, 1] - d[:, 0]).reshape(p.shape[:-1])
    return edge.astype('f4'), rng.random(count)[i[:, 0]].reshape(p.shape[:-1]).astype('f4')


def tree(verts, faces, root, targets, seed, thin, thick, wild=1.0, region=None):
    """
    Blood vessels: the shortest ways over the surface from the root to random places. Ways that meet go on together,
    so they branch like real ones do; the more ways share a piece, the thicker it is.
    Returns pieces: start, end, radius at both.
    """
    rng = np.random.default_rng(seed)
    e = np.vstack([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]])
    size = np.linalg.norm(verts[e[:, 0]] - verts[e[:, 1]], axis=1)
    rough = np.exp(Noise(seed + 1)(verts, 2.2) * 0.8 * wild)
    w = size * (rough[e[:, 0]] + rough[e[:, 1]])
    g = sparse.csr_matrix((np.r_[w, w], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (len(verts),) * 2)
    start = int(np.argmin(np.linalg.norm(verts - np.array(root), axis=1)))
    dist, prev = csgraph.dijkstra(g, indices=start, return_predecessors=True)
    where = np.flatnonzero(np.isfinite(dist) if region is None else np.isfinite(dist) & region(verts))
    load = np.zeros(len(verts))
    for t in rng.choice(where, min(targets, len(where)), replace=False):
        while t != start and t >= 0:
            load[t] += 1
            t = prev[t]
    used = np.flatnonzero(load > 0)
    radius = thin + (thick - thin) * (load / max(load.max(), 1)) ** 0.45
    # the ways follow the corners of the mesh: smooth them
    pos = verts.copy()
    for _ in range(6):
        nxt = pos.copy()
        nxt[used] = 0.5 * pos[used] + 0.5 * pos[prev[used]]
        kids = np.zeros((len(verts), 3))
        num = np.zeros(len(verts))
        np.add.at(kids, prev[used], pos[used])
        np.add.at(num, prev[used], 1)
        has = used[num[used] > 0]
        nxt[has] = 0.5 * pos[has] + 0.25 * pos[prev[has]] + 0.25 * kids[has] / num[has, None]
        pos = nxt
    pr = np.maximum(radius[prev[used]], radius[used])
    pr[prev[used] == start] = radius[used][prev[used] == start]
    return pos[used], pos[prev[used]], radius[used], pr


def tree_field(p, pieces):
    """distance to the vessels, for the points near the surface only"""
    a, b, ra, rb = pieces
    n = 4
    f = np.linspace(0, 1, n, endpoint=False)[:, None, None]
    pts = (a[None] * (1 - f) + b[None] * f).reshape(-1, 3)
    rad = (ra[None] * (1 - f[..., 0]) + rb[None] * f[..., 0]).reshape(-1)
    d, i = cKDTree(pts).query(p, k=6, distance_upper_bound=1.2, workers=-1)
    i = np.minimum(i, len(pts) - 1)
    return np.minimum(np.min(d - rad[i], axis=1), 1.2).astype('f4')


def mix(a, b, t):
    return a + (b - a) * t[..., None]


def rgb(*c):
    return np.float32(c)


# what the inside of a body is made of, as the eye sees it (sRGB)
MUSCLE = rgb(.43, .085, .075)
MUSCLE_DARK = rgb(.25, .035, .035)
FAT = rgb(.66, .50, .31)
VEIN = rgb(.20, .045, .085)
ARTERY = rgb(.55, .07, .06)
SKIN_PALE = rgb(.66, .36, .31)
BLOOD = rgb(.25, .016, .014)


class Organ:
    """
    base( p )            the shape without small details; the low polygon mesh is made from it
    surface( p, d, o )   for points near the surface: returns the final distance, colour and roughness
    lump                 number of soft points in the body of the organ
    vessel               a curve(): what it hangs on, from the organ to the end that is held by the wound; the game bends it
    """
    box = ((-6, -6, -6), (6, 6, 6))
    lump = 8
    links = 4
    tris = 1800
    res = 1024
    cell = 0.045
    fine = None

    def base(self, p):
        raise NotImplementedError

    def trees(self, verts, faces):
        return []

    def blood(self, p, colour, rough, seed, amount=0.5):
        """fresh blood in patches and in every fold"""
        n = Noise(seed)
        wet = step(1.1 - amount, 1.9 - amount, n(p, 3.5) * .7 + n(p, 1.0) * .45)
        return mix(colour, BLOOD * (1 + .4 * n(p, .5)[..., None].clip(-1, 1)), wet * .75), rough * (1 - .5 * wet)


class Heart(Organ):
    box = ((-4.2, -3.6, -4.4), (4.2, 3.6, 9.6))
    lump = 7
    tris = 2600

    def __init__(self):
        self.aorta = curve([(0.3, 0.2, 1.4, .85), (0.4, 0.3, 3.0, .82), (-0.4, 0.2, 4.3, .75), (-1.3, 0, 5.4, .66), (-1.2, .1, 7.2, .60), (-.9, 0, 9.0, .58)])
        self.vessel = self.aorta
        self.pulm = curve([(-0.2, -1.1, 1.0, .8), (0.5, -1.2, 2.6, .75), (1.6, -.7, 3.5, .62), (2.7, -.3, 3.9, .55)])
        self.cava = curve([(-1.7, .5, 1.2, .62), (-1.8, .6, 2.8, .55), (-2.0, .7, 4.0, .5)])
        self.rag = Noise(3)

    def base(self, p):
        rot = turn(0, 22, 0)
        left = ellipsoid(p, (.55, .15, -.7), (1.95, 1.75, 2.95), rot)
        right = ellipsoid(p, (-.75, -.45, -.25), (1.75, 1.5, 2.35), turn(0, 30, 0))
        d = smin(left, right, .55)
        lump = smin(ellipsoid(p, (-1.65, -.1, 1.35), (1.15, 1.2, 1.15)), ellipsoid(p, (1.55, .35, 1.45), (1.0, 1.1, .85)), .3)
        d = smin(d, lump, .3)
        rag = Noise(31)(p, .9) * .22
        for line in (self.aorta, self.pulm, self.cava):
            d = smin(d, torn_tube(p, line, .17, rag), .22)
        return d

    def groove(self, p):
        """between the chambers, where the coronary arteries and the fat are"""
        a = np.abs((p[..., 0] + .15) * .85 + (p[..., 2] + .5) * .35 + np.sin(p[..., 2] * .9) * .15)
        b = np.abs(p[..., 2] - .75 + p[..., 0] * .12)
        return np.minimum(a + step(.6, 2.2, p[..., 2]) * 9 + step(-3.4, -2.6, -p[..., 2]) * 0, b + step(1.0, 2, p[..., 2]) * 9)

    def trees(self, v, f):
        low = lambda q: q[:, 2] < .7
        return [tree(v, f, (.3, -1.7, 1.0), 26, 11, .035, .17, .8, low), tree(v, f, (-.2, 1.8, .9), 24, 12, .035, .15, .8, low),
                tree(v, f, (1.6, 1.0, .8), 16, 13, .03, .15, .9, low)]

    def surface(self, p, d, o):
        n = Noise(5)
        g = self.groove(p)
        top = step(1.0, 2.2, p[..., 2])
        fibre = n(p, .55, (1, 1, 5)) * .012 + n(p, .3) * .006
        fatty = step(.6, .1, g + n(p, 1.0) * .3) * (1 - top)
        lobes = n(p, .5)
        d = d - fibre - fatty * (.07 + .05 * lobes)
        c = mix(MUSCLE * (1 + .22 * n(p, 1.8)[..., None]), MUSCLE_DARK, step(-.5, 1.6, n(p, .8, (1, 1, 4))) * .55)
        c = mix(c, SKIN_PALE * .95, top * .75)
        c = mix(c, FAT * (1 + .16 * lobes[..., None]), fatty * .85)
        r = .34 - .06 * fatty
        for k, t in enumerate(o):
            d2 = smin(d, t - .02, .05)
            c = mix(c, (ARTERY, VEIN, ARTERY)[k] * 1.0, step(.05, -.03, t))
            d = d2
        return d, *self.blood(p, c, r, 7, .35)


class Lung(Organ):
    lump = 10
    tris = 2400
    cell = .052

    def __init__(self, side):
        self.side = side                                # 1 = left, with two lobes; -1 = right, with three
        self.box = ((-4.2, -4.0, -6.4), (4.2, 6.2, 6.4))
        self.vessel = curve([(0, 1.0, .9, .75), (0, 2.4, 1.5, .72), (.2, 3.7, 2.3, .66), (.1, 5.7, 3.0, .6)])

    def fissures(self, p):
        a = np.abs(p[..., 2] * .8 + p[..., 0] * .75 + .3 + np.sin(p[..., 1] * .9) * .25)
        if self.side < 0:
            b = np.abs(p[..., 2] - 1.3 + p[..., 0] * .1) + step(0, -1.0, p[..., 0] + p[..., 2] * .5) * 9
            a = np.minimum(a, b)
        return a

    def base(self, p):
        d = ellipsoid(p, (0, -.3, -.8), (3.2, 2.7, 5.1))
        d = smin(d, ellipsoid(p, (0, -.2, 2.4), (2.1, 1.9, 3.2)), 1.2)
        d = smax(d, p[..., 1] - .9 + .05 * p[..., 2], .8)                               # flat towards the heart
        d = smax(d, -ellipsoid(p, (0, .4, -8.2), (4.4, 3.8, 3.9)), .5)                  # hollow over the liver
        if self.side > 0:
            d = smax(d, -ellipsoid(p, (1.6, 2.2, -2.4), (2.0, 2.2, 2.3)), .5)           # room for the heart
        d = d + .42 * step(.34, 0, self.fissures(p))
        d = smin(d, torn_tube(p, self.vessel, .2, Noise(41)(p, .9) * .2), .25)
        return d

    def trees(self, v, f):
        body = lambda q: q[:, 1] < 1.0
        return [tree(v, f, (0, 1.0, .9), 150, 21, .018, .10, 1.2, body)]

    def surface(self, p, d, o):
        n = Noise(8)
        edge, tint = cells(p, 1500, 4, self.box)
        big, tint2 = cells(p, 150, 5, self.box)
        pipe = step(1.0, 1.8, p[..., 1])
        rings = np.sin(p @ np.float32([.05, 1.0, .5]) * 11)
        lines = step(.13, .02, edge) * (1 - pipe)
        d = d - (.035 * step(0, .4, edge) + .05 * step(0, .8, big) + n(p, 1.6) * .06) * (1 - pipe) - rings * .035 * pipe
        c = rgb(.58, .27, .25) * (1 + .16 * (tint - .5)[..., None] + .22 * (tint2 - .5)[..., None] + .10 * n(p, 2.5)[..., None])
        c = mix(c, rgb(.33, .10, .11), step(.0, 1.7, n(p, 3.0)) * .8)                   # bruised
        c = mix(c, rgb(.20, .07, .08), lines * .5)
        c = mix(c, rgb(.68, .52, .44) * (1 + .1 * rings[..., None]), pipe * .9)
        t = o[0]
        c = mix(c, VEIN, step(.03, -.02, t) * .7)
        return smin(d, t - .005, .04), *self.blood(p, c, np.full(d.shape, .36, 'f4'), 9, .5)


class Stomach(Organ):
    box = ((-5.8, -3.6, -5.6), (6.4, 3.6, 9.0))
    lump = 9
    tris = 2400
    cell = .05

    def __init__(self):
        self.body = curve([(-1.6, 0, 2.9, 1.7), (-2.6, 0, 1.6, 2.35), (-2.1, 0, -.7, 2.35), (-.3, 0, -2.2, 1.95), (1.8, 0, -1.9, 1.45), (3.1, 0, -.9, .95),
                           (4.2, 0, -.3, .8), (4.9, .2, -1.2, .75), (5.0, .4, -2.5, .7)])
        self.vessel = curve([(-.8, 0, 2.6, .75), (.1, 0, 4.0, .62), (.2, .1, 5.6, .55), (0, 0, 7.0, .52), (.1, 0, 8.6, .5)])

    def base(self, p):
        q = p * np.float32((1, 1.22, 1))
        rag = Noise(51)(p, .9) * .2
        return smin(torn_tube(q, self.body, .2, rag), torn_tube(p, self.vessel, .17, rag), .45)

    def trees(self, v, f):
        body = lambda q: q[:, 2] < 3.6
        return [tree(v, f, (3.2, .2, -1.9), 120, 31, .025, .16, .9, body), tree(v, f, (.2, .2, 1.6), 80, 32, .025, .14, .9, body)]

    def surface(self, p, d, o):
        n = Noise(12)
        # soft folds that run along it, and the fine fibres of the muscle
        w = n(p, 2.0, (1.4, 1, 1.4))
        d = d - (.10 * w + .05 * n(p, .9, (2, 1, 1)) + .008 * n(p, .3, (3, 1, 1)))
        c = rgb(.63, .33, .27) * (1 + .15 * n(p, 2.4)[..., None])
        c = mix(c, rgb(.44, .13, .13), step(-.2, 1.9, -w) * .75)
        # fat along the outer edge
        away = np.full(d.shape, 9, 'f4')
        line = curve([(-4.9, 0, 2.0, .1), (-4.4, 0, -1.6, .1), (-1.7, 0, -4.0, .1), (1.5, 0, -3.4, .1), (3.3, 0, -1.9, .1)], 24)
        away = tube(p, line)
        lob = n(p, .55)
        fat = step(.95, .25, away + n(p, 1.2) * .3)
        d = d - fat * (.10 + .07 * lob)
        c = mix(c, FAT * (1 + .15 * lob[..., None]), fat * .85)
        for t, k in zip(o, (VEIN, ARTERY)):
            c = mix(c, k, step(.04, -.03, t) * .9)
            d = smin(d, t - .02, .05)
        return d, *self.blood(p, c, np.full(d.shape, .32, 'f4'), 13, .45)


class Liver(Organ):
    box = ((-6.6, -4.2, -3.6), (6.4, 4.2, 6.6))
    lump = 10
    tris = 2200
    cell = .052

    def __init__(self):
        self.vessel = curve([(-.6, 1.4, 1.0, .7), (-.6, 1.8, 2.4, .62), (-.4, 1.6, 4.2, .56), (-.5, 1.7, 6.2, .52)])
        self.gall = curve([(-1.8, -1.9, -1.9, .85), (-1.6, -.9, -2.0, .75), (-1.2, .3, -1.7, .38), (-.7, 1.2, -1.0, .2)])

    def base(self, p):
        d = ellipsoid(p, (-2.2, 0, 0), (3.9, 3.4, 2.7))
        d = smin(d, ellipsoid(p, (2.2, -.2, .6), (3.8, 2.4, 1.6), turn(0, -8, 0)), 1.0)
        d = smax(d, -ellipsoid(p, (.3, .6, -4.6), (6.5, 4.6, 3.6), turn(0, -10, 0)), .35)   # hollow below, with a sharp edge
        d = d + .5 * step(.35, 0, np.abs(p[..., 0] - .75)) * step(.6, -1.8, p[..., 1])      # between the two halves
        d = smin(d, tube(p, self.gall), .12)
        return smin(d, torn_tube(p, self.vessel, .16, Noise(61)(p, .9) * .2), .25)

    def surface(self, p, d, o):
        n = Noise(14)
        edge, tint = cells(p, 9000, 6, self.box)
        gall = step(.16, .02, tube(p, self.gall))
        pipe = step(1.9, 2.6, p[..., 2]) * step(.4, 1, p[..., 1])
        d = d - .008 * step(0, .2, edge) * (1 - pipe) - .05 * n(p, 2.5) - .006 * n(p, .35)
        c = rgb(.30, .062, .05) * (1 + .2 * n(p, 2.4)[..., None] + .14 * (tint - .5)[..., None])
        c = mix(c, rgb(.18, .025, .03), step(0, 1.8, n(p, 1.4)) * .7)
        c = mix(c, rgb(.46, .20, .15), step(1.0, 2.0, n(p, 1.9)) * .5)
        c = mix(c, rgb(.25, .27, .07) * (1 + .25 * n(p, .9)[..., None]), gall)
        c = mix(c, SKIN_PALE * .85, pipe * .8)
        return d, *self.blood(p, c, np.full(d.shape, .24, 'f4'), 15, .35)


class Kidney(Organ):
    box = ((-2.4, -2.0, -3.2), (6.2, 2.0, 3.2))
    lump = 5
    tris = 1300
    res = 512
    cell = .036

    def __init__(self):
        self.vessel = curve([(.3, 0, 0, .42), (1.6, .1, .2, .40), (3.0, 0, -.1, .36), (4.4, .1, -.8, .32), (5.8, 0, -1.4, .3)])
        self.ureter = curve([(.4, .2, -.4, .3), (1.5, .2, -1.2, .24), (2.0, .1, -2.7, .2)])

    def base(self, p):
        d = smin(ellipsoid(p, (-.1, 0, 1.2), (1.45, 1.15, 1.55)), ellipsoid(p, (-.1, 0, -1.2), (1.45, 1.15, 1.55)), .9)
        d = smin(d, ellipsoid(p, (-.45, 0, 0), (1.35, 1.15, 1.8)), .4)
        d = smax(d, -ellipsoid(p, (1.7, 0, 0), (1.15, .6, 1.0)), .3)
        rag = Noise(71)(p, .8) * .12
        return smin(d, np.minimum(torn_tube(p, self.vessel, .11, rag), torn_tube(p, self.ureter, .08, rag)), .15)

    def trees(self, v, f):
        return [tree(v, f, (.9, 0, .3), 60, 41, .014, .07, 1.0, lambda q: q[:, 0] < 1.2)]

    def surface(self, p, d, o):
        n = Noise(16)
        inner = step(1.3, .5, np.linalg.norm(p - np.float32((1.2, 0, 0)), axis=-1) + .25 * n(p, .7))
        pipe = step(1.4, 1.8, p[..., 0])
        fat = np.maximum(inner, step(1.2, 1.9, n(p, 1.8))) * (1 - pipe)
        lob = n(p, .45)
        d = d - .012 * n(p, .4) - fat * (.05 + .05 * lob)
        c = rgb(.37, .10, .075) * (1 + .18 * n(p, 1.2)[..., None])
        c = mix(c, FAT * (1 + .15 * lob[..., None]), fat * .8)
        c = mix(c, SKIN_PALE * .85, pipe * .85)
        t = o[0]
        c = mix(c, VEIN, step(.02, -.02, t) * .7)
        return smin(d, t, .03), *self.blood(p, c, np.full(d.shape, .28, 'f4'), 17, .4)


class Spleen(Organ):
    box = ((-2.6, -2.2, -3.6), (5.6, 2.2, 3.6))
    lump = 5
    tris = 1100
    res = 512
    cell = .036

    def __init__(self):
        self.vessel = curve([(.3, 0, .2, .38), (1.7, .1, .6, .36), (3.2, 0, .4, .32), (5.2, .1, -.2, .28)])

    def base(self, p):
        q = p.copy()
        q[..., 0] = q[..., 0] + .09 * q[..., 2] ** 2                                    # bent
        d = ellipsoid(q, (0, 0, 0), (1.25, 1.75, 3.1))
        d = smax(d, -ellipsoid(q, (1.9, 0, .2), (1.3, 1.3, 2.0)), .3)
        for z in (-.9, .7, 1.6):
            d = d + .3 * step(.22, 0, np.abs(q[..., 2] - z)) * step(.6, 1.6, q[..., 1])  # its notched edge
        return smin(d, torn_tube(p, self.vessel, .1, Noise(81)(p, .8) * .12), .15)

    def surface(self, p, d, o):
        n = Noise(18)
        pipe = step(1.3, 1.8, p[..., 0])
        d = d - .02 * n(p, .5) - .03 * n(p, 1.4)
        c = rgb(.27, .055, .085) * (1 + .22 * n(p, 1.3)[..., None])
        c = mix(c, rgb(.42, .20, .22), step(.8, 2.0, n(p, .8)) * .5)
        c = mix(c, SKIN_PALE * .85, pipe * .85)
        return d, *self.blood(p, c, np.full(d.shape, .26, 'f4'), 19, .4)


class Brain(Organ):
    box = ((-4.0, -3.4, -6.4), (4.0, 3.4, 3.2))
    lump = 8
    links = 3
    tris = 2400
    cell = .042

    def __init__(self):
        self.vessel = curve([(-1.0, 0, -1.0, .75), (-1.1, 0, -2.4, .62), (-1.0, 0, -3.9, .45), (-1.1, .1, -6.0, .36)])

    def parts(self, p):
        q = p.copy()
        q[..., 1] = np.abs(q[..., 1])
        big = ellipsoid(q, (.1, .95, .35), (3.5, 1.9, 2.3))
        big = smin(big, ellipsoid(q, (.7, 1.6, -.9), (2.0, 1.1, 1.0)), .4)
        big = smax(big, -(p[..., 2] + 1.7), .5)
        small = ellipsoid(q, (-2.2, .85, -1.6), (1.35, 1.35, .95))
        return big, small, q[..., 1]

    def base(self, p):
        big, small, y = self.parts(p)
        big = big + .55 * step(.22, 0, y) * step(-.6, .4, p[..., 2])
        return smin(np.minimum(big, small), torn_tube(p, self.vessel, .12, Noise(91)(p, .7) * .15), .2)

    def trees(self, v, f):
        return [tree(v, f, (.2, .3, 2.6), 110, 51, .014, .08, 1.0, lambda q: q[:, 2] > -1.4)]

    def surface(self, p, d, o):
        n = Noise(20)
        big, small, y = self.parts(p)
        stem = step(-2.4, -2.9, p[..., 2])
        front = step(.15, -.15, big - small) * (1 - stem)
        warp = np.stack([n(p, 2.5) for _ in range(3)], -1) * .16
        g = Noise(21)(p + warp, .82)                                                    # its zero lines are the furrows
        furrow = step(.62, .0, np.abs(g))
        leaf = np.abs(np.sin(p[..., 2] * 13 + n(p, 2.0) * 1.2))
        back = (1 - front) * (1 - stem)
        d = d + front * (.30 * furrow - .06) + back * .09 * step(.5, 0, leaf)
        c = rgb(.60, .35, .32) * (1 + .14 * n(p, 1.5)[..., None])
        c = mix(c, rgb(.30, .06, .06), np.maximum(furrow * front, step(.45, 0, leaf) * back) * .8)
        c = mix(c, rgb(.66, .50, .42), stem * .6)
        t = o[0]
        c = mix(c, VEIN, step(.03, -.02, t) * .8)
        return smin(d, t, .04), *self.blood(p, c, np.full(d.shape, .27, 'f4'), 22, .85)


ORGANS = {
    'heart': Heart,
    'lung_left': lambda: Lung(1),
    'lung_right': lambda: Lung(-1),
    'stomach': Stomach,
    'liver': Liver,
    'kidney': Kidney,
    'spleen': Spleen,
    'brain': Brain,
}
