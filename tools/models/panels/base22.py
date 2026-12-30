# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the twenty-second batch: other colours of walls that are done already. Their pictures share the relief of the first
colour, so the same drawing serves again under a new name (a name is one set of files, and older packs keep theirs)."""
import bpy
import base, base7, base11, base13, beams, columns, walls
from base import *
from walls import scale
from kit import MATS, link

def again(module, drawing, name, add=None):
    """draws `drawing` of an earlier batch as `name`; add() gives more parts"""
    done_ = module.done
    module.done = lambda n, P, w, h, **k: done_(name, P+(add() if add else []), w, h, **k)
    try: return getattr(module, drawing)()
    finally: module.done = done_

def stecolumn1m(): return again(columns, 'stecolumn1a', 'stecolumn1m')
def stewall3by(): return again(columns, 'stewall3b', 'stewall3by')
def stewall3bh(): return again(columns, 'stewall3b', 'stewall3bh')
def post20c(): return again(beams, 'post20', 'post20c')
def minwall4y(): return again(columns, 'minwall4', 'minwall4y')
def minwall13b(): return again(base11, 'minwall13', 'minwall13b')
def enwall16d(): return again(base11, 'enwall16', 'enwall16d')
def lfwall18r(): return again(base13, 'lfwall18a', 'lfwall18r')
def lfwall16l(): return again(walls, 'lfwall16', 'lfwall16l')
def wafer2g(): return again(base7, 'wafer2', 'wafer2g')

# ---- the ribbed dark wall with its lamps lit (lfwall2glow, lfwall2glow2)
def lfwall2l():
    def lamps():
        L = lambda x0, y0, x1, y1, a, b: slab(R(x0, y0, x1, y1, .8), a, b, 'lamp', .1, .08)
        P = [L(x-1.6, y-11, x+1.6, y+11, -2, t) for y in range(32, 512, 64) for x, t in ((16.5, -.75), (49, .1))]+[L(93.4, y0, 96.8, y1, -1.6, -.7) for y0, y1 in ((9, 247), (265, 503))]
        return P+[L(170.5, y-6.5, 185.5, y+6.5, -2.4, -.7) for y in (0, 128, 256, 384, 512)]+[L(249, y-9, 256.5, y+9, -1.8, -.6) for y in (0, 256, 512)]
    return again(base, 'lfwall2', 'lfwall2l', lamps)

# ---- plain painted post with four clamps, pressed edges and bolts (stecolumn1)
def stecolumn1p():
    scale(8, 128); b = body(32); P = []
    for y0, y1 in ((222, 288), (735, 799)):
        for x0, x1 in ((-24, 39), (217, 280)): hole(b, R(x0, y0, x1, y1, 4), .8, 'dark')
    hole(b, R(-24, -24, 280, 5), .7, 'paint'); hole(b, R(-24, 1019, 280, 1050), .7, 'paint'); P.append(bevel(b, .18, 1, 28))
    rib = lambda x, w, y0, y1, d: loft('rib', [[(d0, p/8, 128-y/8) for p, d0 in ((x-w, -.3), (x-w, .02), (x-w*.55, dd), (x+w*.55, dd), (x+w, .02), (x+w, -.3))] for y, dd in ((y1, .03), (y1-9, d), (y0+9, d), (y0, .03))], 'paint')
    for y0, y1 in ((14, 216), (296, 729), (806, 1010)): P += [rib(x, 9, y0, y1, .6) for x in (0, 256)]
    for y0 in (228, 741): P += [slab(R(x0, y0, x1, y0+54, 3), -1.4, .25, 'frame', .08, .12) for x0, x1 in ((-24, 33), (223, 280))]; P += bolts((24, 232), (y0+10, y0+44), .25, .34, .2)
    P += [o for x in (33, 224) for y in (194, 322, 706, 834) for o in columns.screw(x, y, 0, .9)]
    return done('stecolumn1p', P, 32, 128)

# ---- lit ceiling tile: a pane of small pyramids in a steel frame (stetile4sqlight)
def tilelight():
    scale(8, 64); b = plate('body', rect(-3, -3, 67, 67), BACK, 0, 'frame'); hole(b, R(26, 26, 486, 486, 6), 1.6, 'frame'); P = [bevel(b, .2, 1, 28)]
    n = 15; a, w = 3.6, (64-7.2)/n; v, f = [], []
    for j in range(n+1):
        for i in range(n+1): v.append((-1.5, a+i*w, a+j*w))
    for j in range(n):
        for i in range(n):
            c = len(v); v.append((-.45, a+(i+.5)*w, a+(j+.5)*w)); q = (j*(n+1)+i, j*(n+1)+i+1, (j+1)*(n+1)+i+1, (j+1)*(n+1)+i); f += [(q[k], q[(k+1) % 4], c) for k in range(4)]
    me = bpy.data.meshes.new('pane'); me.from_pydata(v, [], f)
    for m in MATS: me.materials.append(bpy.data.materials[m])
    for p in me.polygons: p.material_index = MATS.index('lamp')
    P.append(link(bpy.data.objects.new('pane', me))); P += bolts((13, 499), (13, 256, 499), 0, .5, .25); P += bolts((256,), (13, 499), 0, .5, .25)
    return done('tilelight', P, 64, 64)
