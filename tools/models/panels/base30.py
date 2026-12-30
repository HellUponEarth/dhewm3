# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""More floors, ceilings and trims, after the 70/20/10 rule. Drawn like base27.py: F turns the pixels of the reference sheet into
drawing units, x to the right and y down. On floors nothing stands more than a quarter of a unit above what the player walks on."""
import math
import bpy
import base27
import walls
from base import *
from base6 import rivets
from base23 import bumps
from base27 import setup, r_, f_, flip, round_, studs
from kit import MATS, link

def u(px): return px*base27.F/walls.S
def cone(name, at, x, h, mat='paint', n=4, turn=math.pi/4):
    """many small pyramids as one mesh: (y, z, radius) in game units, their feet at x"""
    v, f = [], []
    for y, z, r in at:
        k = len(v); v += [(x, y+r*math.cos(turn+2*math.pi*i/n), z+r*math.sin(turn+2*math.pi*i/n)) for i in range(n)]+[(x+h, y, z)]; f += [(k+i, k+(i+1) % n, k+n) for i in range(n)]
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f)
    for m in MATS: me.materials.append(bpy.data.materials[m])
    for p in me.polygons: p.material_index = MATS.index(mat)
    return link(bpy.data.objects.new(name, me))

# ---- rusty plating cut into odd shapes, two small vents (a_bluetex1a_02)
def oddplates():
    setup(8, 128, 1024/330); P = [ground(128, 128, 1.5, 'paint')]; Q = lambda q, x=0.0, m='paint', w=.3: slab(f_(*q), -4, x, m, .25, w); B = lambda x0, y0, x1, y1, x=0.0, m='paint', c=2: slab(r_(x0, y0, x1, y1, c), -4, x, m, .25, .3)
    P += [B(-30, 22, 60, 164), Q([(76, 22), (124, 22), (124, 50), (76, 90)]), Q([(70, 112), (130, 64), (130, 48), (174, 48), (174, 160), (142, 160), (112, 122), (70, 122)], -.15), B(181, 22, 226, 62, -.35), B(181, 68, 226, 160), B(244, 22, 360, 158)]
    P += [B(-30, 172, 28, 270, -.2), B(35, 174, 69, 252, -.7), Q([(76, 128), (104, 128), (112, 154), (134, 184), (134, 268), (76, 268)]), Q([(142, 172), (168, 172), (168, 306), (142, 306)], -.3), Q([(176, 172), (360, 172), (360, 280), (318, 280), (318, 296), (296, 306), (176, 306)])]
    P += [B(-30, 288, 14, 360, -.3), B(20, 288, 62, 360), B(70, 278, 86, 360, -.45), B(92, 278, 134, 360), B(142, 330, 360, 360, -.2), B(168, 312, 290, 322, -.6, 'frame'), B(300, 302, 360, 322, -.45)]
    for i, r in ((4, (184, 114, 200, 124)), (11, (181, 180, 210, 216))): cut(P[i], plate('h', r_(*r, 1.5), -.6, 1, 'dark', -.15))
    P += [slab(r_(186, 185, 205, 211, 2), -2, -.15, 'frame', .15, .18)]
    cut(P[11], plate('h', r_(236, 180, 292, 222, 2), -1.3, 1, 'dark', -.25)); P += [slab(r_(240, y, 288, y+6), -2, -.25, 'steel', .2, .16) for y in (186, 197, 208)]
    cut(P[6], plate('h', r_(304, 134, 326, 146, 1.5), -.9, 1, 'dark', -.2)); P += [slab(r_(6, 136, 40, 146, 2), -.4, .22, 'frame', .15, .14)]
    return done('oddplates', P+studs([(x, y) for x, y in ((8, 34), (50, 34), (50, 152), (252, 32), (320, 32), (252, 148), (190, 78), (216, 150), (84, 34), (84, 258), (126, 258), (184, 296), (284, 296), (326, 182), (28, 320), (98, 288), (126, 322))], .8, .22, -.03), 128, 128)

# ---- walkway grate in two halves beside a striped bar (grill_floor)
def halfgrate():
    setup(16, 32, 512/330); P = [ground(32, 32, 1.3), slab(r_(149, -20, 181, 350), -3, 0, 'frame', .1, .1), slab(r_(-20, -20, 350, 13), -3, -.1, 'frame', .1, .1), slab(r_(-20, 317, 350, 350), -3, -.1, 'frame', .1, .1)]
    P += [slab(r_(-20, 10, 15, 320), -3, 0, 'frame', .1, .1), slab(r_(315, 10, 350, 320), -3, 0, 'frame', .1, .1)]
    for x0, x1 in ((13, 151), (179, 317)):
        P += [plate('bar', r_(x0, 18+k*21.4, x1, 28+k*21.4), -1.4, 0, 'paint', .06) for k in range(14)]+[plate('rod', r_(x0+k*23-5, 10, x0+k*23+5, 320), -1.4, -.08, 'paint', .06) for k in range(1, 6)]
    return done('halfgrate', P+rivets([(x*base27.F, y*base27.F) for x in (165,) for y in (24, 306)], -.02, .34, .1, 6), 32, 32)

# ---- three broad planks of plate under a ceiling (sflcgateceiling1)
def threeplanks():
    setup(8, 64, 1024/272); P = [ground(128, 64, 1.7, 'frame')]+[slab(r_(3, y0, 269, y1), -4, 0, 'paint', .5, .4) for y0, y1 in ((9, 41), (52, 83), (94, 126))]
    return done('threeplanks', P+studs([(x, y) for x in (12, 260) for y in (25, 67.5, 110)], .8, .24, -.03), 128, 64)

# ---- ceiling field with a deep tray (ghoceiling2)
def deeptray():
    setup(8, 64, 1024/272); b = body(128, 64); cut(b, plate('h', r_(18, 17, 255, 119, 4), -2.2, 1, 'paint', -1.1)); P = [bevel(b, .35, 1, 30)]
    return done('deeptray', P+studs([(x, y) for x in (8, 264) for y in (8, 68, 128)], .8, .24, -.03), 128, 64)

# ---- hatches in the reactor's floors: a waisted lid in a frame, with holes or with a tread (reactorfloor1, a_reactorfloor2, reactorfloor2)
WAIST = [(50, 26), (150, 26), (160, 36), (160, 122), (140, 152), (140, 246), (160, 276), (160, 364), (150, 374), (50, 374), (40, 364), (40, 276), (60, 246), (60, 152), (40, 122), (40, 36)]
def hatch_(name, tread):
    setup(8, 128, 512/200); b = body(64, 128); cut(b, plate('h', f_(*[(100+(x-100)*1.1, 200+(y-200)*1.03) for x, y in WAIST]), -1.3, 1, 'dark', -.3)); P = [bevel(b, .3, 1, 40)]
    lid = plate('lid', f_(*WAIST), -3, 0, 'frame', .35)
    if not tread:
        cut(lid, plate('h', r_(60, 38, 140, 362, 6), -.35, 1, 'frame', -.25)); [cut(lid, cyl('h', (-2.4, *p2(x*base27.F, (92+k*17.2+(8.6 if x != 100 else 0))*base27.F)), X, u(7), 3, 8, 'dark')) for x in (83, 100, 117) for k in range(13)]
    P.append(bevel(lid, .3, 1, 40))
    if tread:
        P.append(bumps('tread', [(u(56+i*8+4), 128-u(42+j*8), .785 if (i+j) % 2 else -.785) for i in range(11) for j in range(40) if (62 < 42+j*8 < 116 or 282 < 42+j*8 < 362 or (i in range(2, 9) and not (3 < i < 7 and 150 < 42+j*8 < 252)) or 42+j*8 <= 62)], 1.0, .3, -.02, .14, 'frame'))
        P += [slab(r_(90, 160, 110, 240, 3), -.5, .12, 'frame', .12, .12)]
    else: P += [slab(r_(82, y, 118, y+7, 1), -.5, -.1, 'frame', .12, .1) for y in (50, 343)]
    for x0, x1 in ((27, 48), (152, 173)): P += [slab(r_(x0, y, x1, y+9, 1), -1, .16, 'frame', .12, .12) for y in (52, 92, 300, 340)]
    P += [slab(r_(x0, 160, x0+9, 240, 2), -.5, .2, 'frame', .12, .14) for x0 in (13, 178)]
    return done(name, P+studs([(x, y) for x in (12, 188) for y in (14, 120, 280, 386)], .7, .18, -.03), 64, 128)
def holehatch(): return hatch_('holehatch', False)
def treadhatch(): return hatch_('treadhatch', True)

# ---- six-sided plates with triangles between them (gothoneytrap2)
def honeyplates():
    setup(8, 128, 1024/400); P = [ground(128, 128, .55, 'frame')]
    hexa = [(200, 63), (0, 63), (400, 63), (200, 338), (0, 338), (400, 338)]+[(x, y) for x in (-100, 100, 300, 500) for y in (137, 263)]+[(x, y) for x in (0, 200, 400) for y in (-62, 463)]
    for cx, cy in hexa: P.append(plate('hex', f_(*[(cx+66*math.cos(math.pi/3*k), cy+58.5/.866*math.sin(math.pi/3*k)) for k in range(6)]), -2, 0, 'paint', .3))
    for cx, cy in [(x, 200) for x in (0, 200, 400)]+[(x, y) for x in (100, 300, -100, 500) for y in (0, 400)]:
        for dx, dy, s in ((0, -52, 1), (-35, -19, -1), (35, -19, -1), (-35, 19, 1), (35, 19, 1), (0, 52, -1)):
            P.append(plate('tri', f_(*[(cx+dx+26*math.cos(s*(math.pi/2+2*math.pi/3*k)), cy+dy+26*math.sin(s*(math.pi/2+2*math.pi/3*k))) for k in ((0, 1, 2) if s > 0 else (2, 1, 0))]), -2, -.06, 'paint', .24))
    return done('honeyplates', P, 128, 128)

# ---- four pads of small pyramids (stetilepygrip4)
def gripfloor():
    setup(8, 64, 1.0); P = [body(64, 64)]
    for x0 in (14, 270):
        for y0 in (14, 270): cut(P[0], plate('h', r_(x0, y0, x0+228, y0+228), -.8, 1, 'paint', -.1)); P.append(cone('grip', [((x0+16.3*(2*i+1))/8, 64-(y0+16.3*(2*j+1))/8, 2.55) for i in range(7) for j in range(7)], -.8, .8))
    return done('gripfloor', P, 64, 64)

# ---- four glazed tiles (stectile1quad, stetile1green)
def quadtile():
    setup(8, 64, 1.0); P = [ground(64, 64, .2, 'paint')]+[bevel(plate('t', r_(x+2.5, y+2.5, x+253.5, y+253.5, 4), -2, 0, 'paint', .06), .2, 2, 40) for x in (0, 256) for y in (0, 256)]
    return done('quadtile', P, 64, 64)

# ---- a door's gutter: two strips and a channel with clamps in it (deldoorgutter)
def doorgutter():
    setup(8, 128, 256/100); P = [ground(32, 128, 2.6, 'frame')]+[slab(r_(x0, -20, x1, 420), -4, 0, 'paint', .3, .25) for x0, x1 in ((-20, 33), (67, 120))]
    P += [slab(r_(41, -20, 59, 420), -4, -1.7, 'frame', .3, .2)]
    for y in (100, 300): P += [slab(r_(28, y-17, 72, y+17, 3), -3, -.45, 'frame', .2, .2), slab(r_(41, y-11, 59, y+11, 2), -1, .0, 'frame', .15, .15)]+[slab(r_(x0, y-2, x1, y+2), -.3, .16, 'paint', .06, .06) for x0, x1 in ((-10, 30), (70, 110))]
    P += [slab(r_(36, 156, 64, 240, 3), -3, -.8, 'frame', .25, .2)]+[slab(r_(x, 176, x+5, 220), -.3, .18, 'paint', .1, .1) for x in (24, 71)]
    return done('doorgutter', P+studs([(x, y) for x in (12, 88) for y in (30, 200, 370)], .6, .16, -.03), 32, 128)

# ---- pipe sunk between two edges, one of them coloured (a_insettrim)
def sunkpipe():
    setup(8, 64, 256/200); P = [ground(32, 64, 4.6, 'frame'), slab(r_(-20, -20, 62, 420), -6, 0, 'paint', .35, .3), slab(r_(146, -20, 220, 420), -6, 0, 'paint', .35, .3)]
    P += [vp(97*base27.F, 25*base27.F, -20*base27.F, 420*base27.F, -3.6, 'steel', 16)]+[vp(97*base27.F, r*base27.F, a*base27.F, b*base27.F, -3.6, 'frame', 16) for r, a, b in ((29, 94, 128), (32, 130, 190), (29, 192, 232), (29, 276, 322))]+[vp(136*base27.F, 6*base27.F, -20*base27.F, 420*base27.F, -2.0, 'dark', 8)]
    P += [slab(r_(124, 146, 158, 222, 2), -2.6, .2, 'frame', .2, .2)]+[slab(r_(140, y, 154, y+52, 1), -2, .12, 'frame', .12, .14) for y in (46, 280)]
    return done('sunkpipe', P+studs([(x, y) for x in (16, 182) for y in (60, 200, 340)], .5, .16, -.03), 32, 64)

# ---- flat strip with two notches (sflframetrim1)
def notchstrip():
    setup(16, 8, 1024/2000); P = [ground(64, 8, 1.2, 'frame')]; b = plate('b', r_(-60, 14, 2060, 386), -3, 0, 'paint', .12)
    for y0, y1 in ((-60, 62), (338, 460)): cut(b, plate('h', r_(1028, y0, 1150, y1), -4, 1, 'dark', -.1))
    return done('notchstrip', P+[bevel(b, .22, 1, 40)]+studs([(x, 200) for x in (120, 700, 1420, 1880)], .55, .18, -.03), 64, 8)
