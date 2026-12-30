# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Bundles of cables that repeat along their length. Used twice: base20.py models them, make_panels.py finds the cable under a
point of the surface to give it its colour. World units, y from the upper edge."""
import numpy as np

def wave(a, b, k): return [round(a+b*np.sin(2*np.pi*(i/8+k*.37)*(1+k % 2)), 2) for i in range(8)]
# width, height, cables: kind, radius, depth of the middle, height at eight places along the picture
BUNDLES = {
    'hoser5': (128, 64, [('dark', 1.25, -4.3, wave(y, .9, k)) for k, y in enumerate((.6, 6, 9.4, 14.6, 18.6, 21.2, 24, 28.4, 33.4, 35.8, 41.6, 43.6, 49, 51, 54, 59, 61, 63.2))]+
        [('thin', 2, -3.5, [v/2 for v in q]) for q in ((10, 9, 6, 4, 4, 6, 9, 11), (20, 20, 19, 17, 16, 17, 20, 22), (28, 28, 29, 28, 27, 28, 30, 30), (43, 44, 48, 50, 46, 45, 44, 42), (75, 75, 74, 72, 71, 71, 72, 74), (80, 81, 80, 79, 81, 80, 78, 78), (103, 105, 108, 106, 102, 103, 99, 100), (115, 117, 118, 116, 113, 113, 111, 112))]+
        [('thick', 3, -3, [v/2 for v in q]) for q in ((52, 52, 46, 37, 35, 35, 38, 46), (64, 65, 65, 64, 62, 60, 57, 59), (93, 95, 95, 90, 89, 90, 86, 86))]),
    'gohoser': (128, 32, [('dark', 1.05, -1.9, [v/4 for v in q]) for q in ((4, 5, 8, 11, 8, 5, 5, 4), (22, 23, 27, 30, 28, 26, 26, 24), (40, 40, 43, 47, 48, 48, 46, 42), (44, 45, 48, 51, 54, 55, 52, 48), (64, 63, 66, 70, 73, 75, 71, 67), (70, 71, 75, 78, 80, 80, 77, 73), (94, 94, 98, 101, 100, 99, 98, 95), (118, 118, 120, 122, 121, 122, 120, 118), (126, 127, 128, 130, 129, 128, 127, 126))]+
        [('thin', 1.4, -1.4, [v/4 for v in q]) for q in ((14, 16, 21, 21, 15, 16, 17, 15), (28, 29, 36, 38, 35, 35, 34, 30), (53, 52, 55, 59, 62, 64, 60, 55), (106, 106, 109, 111, 110, 109, 108, 106))]+
        [('thick', 1.45, -1.35, [v/4 for v in (82, 82, 90, 93, 90, 89, 88, 85)])])}

RIBS = 56     # raised ribs on each sleeved cable of hoser5
LEAN = .9     # how far they lean: half ribs per radian around the cable
def height(ys, w, x):
    """a smooth curve through the eight places that closes on itself at the picture's edge"""
    t = np.asarray(x, float)/w*8; i = np.floor(t).astype(int); t = t-i; y = np.asarray(ys, float); a, b, c, d = (y[(i+k) % 8] for k in (-1, 0, 1, 2))
    return b+.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)))
def kinds(name, P):
    """the kind of the nearest cable: 0 dark, 1 thin, 2 thick. P is depth, across, up"""
    w, h, L = BUNDLES[name]; best = np.full(len(P), 1e9); kind = np.zeros(len(P), int)
    for k, r, x, ys in L:
        y = height(ys, w, P[:, 1])
        for o in (-h, 0, h):
            d = np.hypot(P[:, 0]-x, h-P[:, 2]-y-o)-r; m = d < best; best[m] = d[m]; kind[m] = ('dark', 'thin', 'thick').index(k)
    return kind
def braid(P):
    """0 to 1: the threads of the sleeves of hoser5, which run along the ribs in strands that cross"""
    w, h, L = BUNDLES['hoser5']; o = np.full(len(P), .5); best = np.full(len(P), 1e9)
    for k, r, x, ys in L:
        y = height(ys, w, P[:, 1])
        for s in (-h, 0, h):
            b = h-P[:, 2]-y-s; d = np.hypot(P[:, 0]-x, b)-r; m = d < best; best[m] = d[m]
            if k != 'thin': o[m] = .5; continue
            a = np.arctan2(b[m], P[:, 0][m]-x); t = 2*np.pi*(P[:, 1][m]*RIBS/w-a*LEAN/2); o[m] = .5+.5*np.sin(t*3)*np.cos(a*7)
    return o
def normals(name, P, N):
    """the round surface of the cables, and of the ribs on the sleeves, at the corners P. Other corners keep their normals N"""
    w, h, L = BUNDLES[name]; out = np.array(N, float); best = np.full(len(P), .6)
    for kind, r, x, ys in L:
        u = P[:, 1]; y = height(ys, w, u); slope = (height(ys, w, u+.25)-height(ys, w, u-.25))*2; l = np.hypot(1, slope)
        for o in (-h, 0, h):
            b = (h-P[:, 2]-y-o)/l; a = P[:, 0]-x; d = np.hypot(a, b); k = np.abs(d-r); turn = np.arctan2(b, a); along = 0
            if kind == 'thin' and name == 'hoser5': along = .24*2*np.pi*RIBS/w*np.sin(2*np.pi*(u*RIBS/w-turn*LEAN/2+.5))
            n = np.stack([a/d, (along-b/d*slope)/l, -(b/d+along*slope)/l], 1)
            n /= np.linalg.norm(n, axis=1)[:, None]; m = (k < best) & ((n*N).sum(1) > .3); best[m] = k[m]; out[m] = n[m]
    return out
