# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The first batch of floors. They cover more of a level than any wall and lie in view all the time, so each one spends its triangles
on what the light catches and has no rounded edges inside its slots. Nothing stands more than a quarter of a unit above the floor
the player walks on. Drawn like base9.py, x to the right and y down."""
import math
import bpy, walls
from base import *
from base6 import rivets
from base13 import pp
from walls import scale
from kit import MATS, link

def bumps(name, at, a, b, x, h, mat='paint'):
    """many small raised lozenges as one mesh: (y, z, direction) in game units, a and b half their length and width"""
    v, f = [], []
    for y, z, t in at:
        c, s = math.cos(t), math.sin(t); n = len(v); v += [(x-.02, y+p*c-q*s, z+p*s+q*c) for p, q in ((a, 0), (0, b), (-a, 0), (0, -b))]+[(x+h, y+k*c, z+k*s) for k in (a*.5, -a*.5)]
        f += [(n, n+1, n+4), (n+1, n+5, n+4), (n+1, n+2, n+5), (n+2, n+3, n+5), (n+3, n+4, n+5), (n+3, n, n+4)]
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f)
    for m in MATS: me.materials.append(bpy.data.materials[m])
    for p in me.polygons: p.material_index = MATS.index(mat)
    return link(bpy.data.objects.new(name, me))

def slot(b, x0, y0, x1, y1, d):
    """a slot with a sloped rim that catches the light, also from the side"""
    hole(b, R(x0-.5, y0-.5, x1+.5, y1+.5), .4, 'paint', taper=1.4); hole(b, R(x0, y0, x1, y1), d, 'dark')

# ---- iron grate, four columns of fifteen slots (sflgrate2, a_sflgrate2)
def floorgrate():
    scale(8, 64); b = body(64, 64)
    for x in (31, 151, 271, 391):
        for k in range(15): slot(b, x, 32+k*31.6-7, x+91, 32+k*31.6+7, 2.6)
    for r in (R(-9, -9, 5, 521), R(507, -9, 521, 521), R(-9, -9, 521, 5), R(-9, 507, 521, 521)): cut(b, plate('g', r, -.35, 1, 'paint'))
    return done('floorgrate', [b]+rivets([(x, y) for x in (18, 494) for y in (18, 256, 494)]+[(256, 18), (256, 494)], 0, .75, .16, 7), 64, 64)

# ---- cast plate with rows of slots, held by clips all around (sfloor)
def floorslots():
    scale(8, 64); P = [ground(64, 64, 1.5)]; q = 1.575
    b = plate('plate', R(20*q, 19*q, 311*q, 309*q, 10), -4, -.15, 'paint', .35)
    def slot(x, y0, y1): w = 5*q; cut(b, plate('h', poly((x-w*.45, y0), (x+w*.45, y0), (x+w, y0+7), (x+w, y1-7), (x+w*.45, y1), (x-w*.45, y1), (x-w, y1-7), (x-w, y0+7)), -2.6, 1, 'dark'))
    for i, x in enumerate((35, 63, 92, 120, 149, 178, 206, 235, 263, 292)):
        for y0, y1 in ((40, 80), (112, 150)): slot(x*q, y0*q, y1*q)
        if i in (1, 3, 6, 8): slot(x*q, 192*q, (292 if i != 8 else 262)*q)
        else: slot(x*q, 190*q, 222*q); (i < 8) and slot(x*q, 255*q, 292*q)
    P.append(bevel(b, .22, 1, 40)); tag = slab(R(246*q, 268*q, 301*q, 301*q, 4), -.3, .1, 'frame', .06, .08); P.append(tag)
    P += [slab(R(x0*q, y0*q, x1*q, y1*q, 4), -1.6, .05, 'frame', .2, .2) for x0, y0, x1, y1 in ((33, -5, 73, 9), (254, -5, 293, 9), (33, 315, 73, 331), (254, 315, 293, 331), (-5, 33, 12, 74), (-5, 251, 12, 291), (314, 33, 331, 74), (314, 251, 331, 291))]
    P += [slab(R(x0*q, y0*q, x1*q, y1*q), -1.6, -.5, 'frame', .1, .12) for x0, y0, x1, y1 in ((-5, 80, 15, 246), (311, 80, 331, 246), (80, -5, 247, 13), (80, 313, 247, 331))]
    return done('floorslots', P, 64, 64)

def deck(x, y, s):
    """a deck plate with its upper left corner at x, y: four big studs, nine rivets, a lifting handle at each end. s = side / 325"""
    q = lambda a, b: (x+a*s, y+b*s); b = plate('deck', poly(*[q(*p) for p in ((18, 3), (307, 3), (322, 18), (322, 307), (307, 322), (18, 322), (3, 307), (3, 18))]), -4, 0, 'paint', .3)
    for v in (30, 295): cut(b, plate('h', poly(q(131, v-10), q(195, v-10), q(195, v+10), q(131, v+10)), -.7, 1, 'dark'))
    P = [bevel(b, .22, 1, 40)]+[slab(R(*q(136, v-4), *q(190, v+4)), -.9, -.18, 'steel', .08, .08) for v in (30, 295)]; k = s*325/walls.S/64
    for a in (30, 294):
        for c in (30, 294): p = p2(*q(a, c)); P += [cyl('stud', (-.03, *p), X, 2.7*k, .16, 14, 'frame', 2.3*k), cyl('top', (.1, *p), X, 1.2*k, .12, 10, 'steel', .95*k)]
    return P+rivets([q(a, c) for a in (97, 162, 227) for c in (97, 162, 227)], 0, 1.05*k, .16, 8, 'frame')
# ---- four deck plates (sofloor1) and a single big one (a_sofloor1)
def deckplates():
    scale(4, 128); P = [ground(128, 128, 1.1)]
    for x in (0, 256):
        for y in (0, 256): P += deck(x, y, 256/325)
    P += [slab(poly((302-36, 330), (302, 330-44), (302+36, 330), (302, 330+44)), -.2, .06, 'accent', w=.05)]
    return done('deckplates', P, 128, 128)
def deckplate():
    scale(4, 128); return done('deckplate', [ground(128, 128, 1.1)]+deck(0, 0, 512/325), 128, 128)

# ---- hexagons with slanted ribs, clipped to one another (cavhexfloor2, cavhexrubber1)
def hexfloor():
    scale(4, 128); P = [ground(128, 128, 1.1)]; q = 512/325
    def six(cx, cy, k): return [(cx+k*x, cy+k*y) for x, y in ((0, -107), (81.25, -55.5), (81.25, 55.5), (0, 107), (-81.25, 55.5), (-81.25, -55.5))]
    def clip(cx, cy, k, m, c):   # where the line y = m x + c crosses the hexagon
        p = six(0, 0, k); hits = []
        for (ax, ay), (bx, by) in zip(p, p[1:]+p[:1]):
            u, v = ay-m*ax-c, by-m*bx-c
            if u*v < 0: t = u/(u-v); hits.append((cx+ax+t*(bx-ax), cy+ay+t*(by-ay)))
        return sorted(hits)
    for cx, cy, m in ((81.25, 106, -.6), (243.75, 106, -.6), (0, 268.5, .6), (162.5, 268.5, .6), (325, 268.5, .6), (0, -56.5, .6), (162.5, -56.5, .6), (325, -56.5, .6)):
        at = lambda pts: poly(*[(x*q, y*q) for x, y in pts]); b = plate('hex', at(six(cx, cy, .978)), -4, 0, 'paint', .15); cut(b, plate('h', at(six(cx, cy, .83)), -.5, 1, 'paint', -.12)); P.append(bevel(b, .2, 1, 24))
        for k in range(-15, 16):
            e = clip(cx, cy, .79, m, k*9.2)
            if len(e) == 2 and e[1][0]-e[0][0] > 6 and max(e[0][1], e[1][1]) > -4: a, c = [(x*q, y*q) for x, y in e]; P.append(beam(a, c, 6.4, -.6, -.04, 'paint', w2=0))
    for x, y, w, h in ((162.5, 106, 6, 11), (0, 106, 6, 11), (325, 106, 6, 11), (81.25, 268.5, 6, 11), (243.75, 268.5, 6, 11)): P.append(slab(R((x-w)*q, (y-h)*q, (x+w)*q, (y+h)*q, 3), -1.2, .1, 'frame', .12, .14))
    for x, y, m in ((121.9, 187.2, -.63), (284.4, 187.2, -.63), (121.9, 24.8, .63), (284.4, 24.8, .63)): P.append(beam(((x-10)*q, (y-10*m)*q), ((x+10)*q, (y+10*m)*q), 17, -1.2, .1, 'frame', w2=.14))
    return done('hexfloor', P, 128, 128)

# ---- tread plate with cut corners between raised blocks (a_diafloor_1b)
def treadplate():
    scale(8, 64); P = [ground(64, 64, 1.1, 'frame')]; q = 512/960
    p = [(56, 97), (229, 97), (291, 31), (674, 31), (739, 97), (912, 97), (912, 857), (739, 857), (674, 925), (291, 925), (229, 857), (56, 857)]; P.append(pp(-3, [(x*q, y*q) for x, y in p], 0, 'paint', .35, .24))
    P += [slab(R(x0*q, y0*q, x1*q, y1*q, 2), -2, -.1, 'frame', .2, .16) for x0, x1 in ((52, 134), (152, 202), (768, 814), (834, 916)) for y0, y1 in ((32, 82), (872, 922))]
    P += [slab(R(x0*q, y0*q, x1*q, y1*q), -2, -.45, 'frame', .15, .14) for x0, y0, x1, y1 in ((-9, -9, 18, 969), (942, -9, 969, 969), (18, -9, 942, 14), (18, 946, 942, 969))]
    at = []
    for j in range(-1, 12):
        for k in range(13):
            if j in (-1, 11) and not 3 <= k <= 9: continue
            at += [((113+62.4*k)*q/8, 64-(147+63*j)*q/8, -.72)]+[((144+62.4*k)*q/8, 64-(178+63*j)*q/8, .72)]*(k < 12)
    return done('treadplate', P+[bumps('tread', at, 1.45, .42, 0, .2)], 64, 64)

# ---- plain steel plate (sflpanel1d)
def flatplate1d():
    scale(8, 64); P = [ground(64, 64, .9), pp(-3, box(9, 9, 503, 503, 6), 0, 'paint', .3, .24)]
    return done('flatplate1d', P+[cyl('screw', (-.02, *p2(x, y)), X, .8, .1, 10, 'steel', .62) for x in (36, 476) for y in (36, 476)], 64, 64)

# ---- four glazed tiles (stectile1quad2)
def floortiles():
    scale(8, 64); P = [ground(64, 64, .5)]
    for i, (x, y) in enumerate(((0, 0), (256, 0), (0, 256), (256, 256))): P.append(pp(-3, box(x+4, y+4, x+252, y+252, 3), (0, -.05, -.03, -.01)[i], 'paint', .12, .2))
    return done('floortiles', P, 64, 64)
