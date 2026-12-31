# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The second batch of floors and ceilings. The same rules as in base23.py: few triangles, nothing that sticks out of a floor."""
import bpy, base23, walls
from base import *
from base6 import rivets
from base13 import pp

from base22 import again
from base23 import bumps, slot
from walls import scale
from kit import MATS, link

def pyramids(n, a, w, x0, x1, mat='paint'):
    """n x n pyramids that touch, from a on, each w wide, in game units"""
    v = [(x0, a+i*w, a+j*w) for j in range(n+1) for i in range(n+1)]; f = []
    for j in range(n):
        for i in range(n):
            c = len(v); v.append((x1, a+(i+.5)*w, a+(j+.5)*w)); q = (j*(n+1)+i, j*(n+1)+i+1, (j+1)*(n+1)+i+1, (j+1)*(n+1)+i); f += [(q[k], q[(k+1) % 4], c) for k in range(4)]
    me = bpy.data.meshes.new('pyramids'); me.from_pydata(v, [], f)
    for m in MATS: me.materials.append(bpy.data.materials[m])
    for p in me.polygons: p.material_index = MATS.index(mat)
    return link(bpy.data.objects.new('pyramids', me))
def rows_(prof, x0, x1, mat):   # a profile of (depth, drawing y) drawn to the right
    return loft('rows', [[(d, x/walls.S, walls.H-y/walls.S) for d, y in prof] for x in (x0, x1)], mat)

# ---- big plate in a frame, tabs around it (sflpanel8)
def bigplate():
    scale(4, 128); q = 1.6; P = [ground(128, 128, 1.0)]
    P += [slab(R(*[c*q for c in r]), -3, -.2, 'frame', .1, .16) for r in ((-8, -8, 7, 328), (313, -8, 328, 328), (7, -8, 313, 7), (7, 313, 313, 328))]
    P.append(pp(-3, box(11*q, 11*q, 309*q, 309*q, 4), 0, 'paint', .3, .24))
    for a in (82, 240): P += [slab(R(*[c*q for c in r]), -1, .06, 'frame', .08, .1) for r in ((a-10, 4, a+10, 16), (a-10, 304, a+10, 316), (4, a-10, 16, a+10), (304, a-10, 316, a+10))]
    return done('bigplate', P+rivets([(x*q, y*q) for x in (22, 140, 180, 298) for y in (22, 140, 180, 298)], 0, 1.0, .14, 8), 128, 128)

# ---- long plate that sinks towards a pale rail (gothallpanel2)
def railplate():
    scale(10, 32); P = [ground(128, 32, 1.6)]
    b = bevel(rows_([(-4, 4), (0, 4), (0, 158), (-.55, 262), (-4, 262)], 7, 1273, 'paint'), .16, 1)
    cut(b, plate('h', R(112, 30, 216, 52, 3), -.8, 1, 'dark')); cut(b, plate('h', R(566, 231, 708, 268, 3), -1.5, 1, 'dark')); P.append(b)
    P += [slab(R(462, -8, 820, 34, 3), -2, .12, 'frame', .12, .14), slab(R(-8, 266, 1288, 328), -3, -.05, 'frame', .12, .16), slab(R(576, 240, 698, 256, 2), -2, -.75, 'steel', .1, .1), slab(R(122, 37, 206, 46, 1), -1, -.45, 'steel', .06, .08)]
    P += [slab(R(x-7, 203, x+7, 236, 5), -.9, .05, "steel", .2, .16) for x in (160, 480, 800, 1120)]
    return done('railplate', P+rivets([(x, 293) for x in range(80, 1280, 160)]+[(480, 14), (802, 14)], 0, .6, .14, 7), 128, 32)

# ---- concrete with four rows of slots (floorvent02)
def concretevent():
    scale(16, 32); b = body(32, 32); q = 1.6
    for y0, y1 in ((9, 68), (90, 148), (170, 228), (250, 308)):
        for k in range(16): hole(b, R((10+20*k-4)*q, y0*q, (10+20*k+4)*q, y1*q), 1.6, 'dark')
    grv(b, -20, 157*q, 540, 161*q, .3); return done('concretevent', [b], 32, 32)

# ---- plain square tile (ghotile3, stetile3); shallow, because it also covers shelves of two units, whose other side is seen
def plaintile():
    scale(8, 64); return done('plaintile', [ground(64, 64, .6), pp(-1.2, box(1.5, 1.5, 510.5, 510.5, 2), 0, 'paint', .05, .12)], 64, 64)

# ---- iron grates with staggered slots (sflgrate5, sflgrate4)
def brickgrate(name, rows, h):
    scale(10, h); b = body(64, h)
    for k in range(rows):
        for x0, x1 in ((38, 76), (113, 227), (263, 377), (413, 527), (563, 602)) if k % 2 == 0 else ((38, 152), (188, 302), (338, 452), (488, 602)): slot(b, x0, 40*k+33, x1, 40*k+47, 2.4)
    m = h*5; w = m*.42
    for x0, x1 in ((-20, 10), (630, 660)): hole(b, R(x0, m-w, x1, m+w), .5, 'dark')
    for r in (R(-20, -20, 660, 5), R(-20, h*10-5, 660, h*10+20)): cut(b, plate('g', r, -.35, 1, 'paint'))
    return done(name, [b]+rivets([(x, y) for x in (17, 623) for y in (17, h*10-17)], 0, .75, .16, 7), 64, h)
def slotgrate5(): return brickgrate('slotgrate5', 7, 32)
def slotgrate4(): return brickgrate('slotgrate4', 3, 16)

def clipped(q=1.6):   # the frame of the next two: rails with clips at the quarters
    r_ = lambda *r: R(*[c*q for c in r]); P = [slab(r_(*r), -3, -.1, 'frame', .12, .18) for r in ((6, 6, 17, 314), (303, 6, 314, 314), (17, 6, 303, 17), (17, 303, 303, 314))]
    P += [slab(r_(*r), -2, .08, 'frame', .15, .16) for r in ((74, 1, 80, 14), (240, 1, 246, 14), (74, 306, 80, 319), (240, 306, 246, 319), (1, 74, 14, 80), (1, 240, 14, 246), (306, 74, 319, 80), (306, 240, 319, 246))]
    return P+[slab(r_(*r), -2, -.35, 'frame', .15, .16) for r in ((20, -8, 72, 3), (248, -8, 300, 3), (20, 317, 72, 328), (248, 317, 300, 328), (-8, 20, 3, 72), (-8, 248, 3, 300), (317, 20, 328, 72), (317, 248, 328, 300))]
# ---- grate of upright bars (a_sflpanel4a)
def bargrate():
    scale(8, 64); q = 1.6; P = [ground(64, 64, 2.8)]+clipped()
    for k in range(15): x = 23+19.6*k; P.append(slab(R((x-6)*q, 15*q, (x+6)*q, 305*q), -2.6, -.12, 'paint', .15, .2))
    P += [slab(R(15*q, y*q, 305*q, (y+9)*q), -2.6, -.5, 'paint', 0, 0) for y in (17, 32, 279, 294)]; return done('bargrate', P, 64, 64)
# ---- plate of blunt studs (sflpanel4b)
def studplate():
    scale(8, 64); return done('studplate', [ground(64, 64, 1.0)]+clipped()+[slab(R(26, 26, 486, 486), -3, -1.0, 'paint', 0, 0), pyramids(16, 3.9, 56.2/16, -.98, .12)], 64, 64)

# ---- cast plate with raised studs at both ends (a_skpanel5)
def studlid():
    scale(5, 64); rim = slab(R(4, 4, 156, 316, 9), -3, -.35, 'frame', .35, .22); cut(rim, plate('g', R(23, 25, 137, 295), -2.7, 1, 'frame')); P = [ground(32, 64, 1.4, 'frame'), rim]; b = plate('lid', R(17, 18, 143, 302, 7), -3, 0, 'paint', .3); cut(b, plate('h', R(24, 27, 136, 293, 5), -.4, 1, 'paint', -.2)); P.append(bevel(b, .2, 1, 24))
    at = [(x, y) for y, xs in ((38, (40, 80, 120)), (58, (60, 100)), (78, (40, 80, 120)), (97, (60, 100))) for x in xs]; at += [(x, 320-y) for x, y in at]
    P += [cyl('stud', (-.42, *p2(*p)), X, 1.05, .4, 9, 'paint', .75) for p in at]; P += [slab(R(x0, y0, x1, y1, 2), -2, -.05, 'frame', .15, .16) for x0, x1 in ((-6, 9), (151, 166)) for y0, y1 in ((92, 118), (150, 170), (200, 226))]
    return done('studlid', P+[slab(R(a, y, a+34, y+5), -1, -.2, 'frame', .06, .08) for a in (22, 104) for y in (9, 306)], 32, 64)

# ---- smooth plate held by eight clips (sflpanel1b)
def clipplate():
    scale(8, 64); q = 1.6; P = [ground(64, 64, 1.1), pp(-3, box(5*q, 5*q, 315*q, 315*q, 3), 0, 'paint', .3, .24)]
    return done('clipplate', P+[slab(R(*[c*q for c in r], 3), -2, .1, 'frame', .12, .16) for r in ((33, -8, 73, 6), (248, -8, 288, 6), (33, 314, 73, 328), (248, 314, 288, 328), (-8, 32, 6, 70), (-8, 250, 6, 288), (314, 32, 328, 70), (314, 250, 328, 288))], 64, 64)

# ---- small ribbed plate between two bands (grill_floor3, grill_floor5)
def grillplate():
    scale(16, 32); q = 1.6; P = [ground(32, 32, 1.6)]; b = plate('plate', R(-8, 27*q, 520, 293*q), -3, -.3, 'paint'); 
    for y0, y1 in ((33, 146), (174, 287)):
        for k in range(11): x = 25+27*k; cut(b, plate('h', poly(*[(a*q, c*q) for a, c in ((x-2, y0), (x+2, y0), (x+6, y0+6), (x+6, y1-6), (x+2, y1), (x-2, y1), (x-6, y1-6), (x-6, y0+6))]), -1.1, 1, 'dark'))
    P += [b]+[slab(R(-8, y0*q, 520, y1*q), -3, 0, 'frame', .15, .14) for y0, y1 in ((-8, 25), (295, 328))]+[slab(R(53*q, 299*q, 106*q, 308*q, 1), -.1, .08, 'steel', .04, .05)]
    return done('grillplate', P, 32, 32)

# ---- the clean tread plate with two tags (diafloor)
def treadplate2(): return again(base23, 'treadplate', 'treadplate2', lambda: [slab(R(x0*1.6, y0*1.6, x1*1.6, y1*1.6, 2), -.1, .24, 'frame', .05, .06) for x0, y0, x1, y1 in ((258, 48, 284, 90), (258, 94, 284, 140), (31, 210, 40, 274))])
# ---- rusty slotted floors, whole and at half height (a_sfloor_04, a_sfloor_02, a_sfloor_03)
def rustslots(): return again(base23, 'floorslots', 'rustslots')
def rustslots2():
    scale(8, 32); P = [ground(64, 32, 1.5)]; b = plate('plate', R(28, 8, 484, 248, 6), -4, -.15, 'paint', .35)
    def slot(x, y0, y1): cut(b, plate('h', poly((x-4, y0), (x+4, y0), (x+9, y0+7), (x+9, y1-7), (x+4, y1), (x-4, y1), (x-9, y1-7), (x-9, y0+7)), -2.6, 1, 'dark'))
    for i in range(10):
        x = 54+45.2*i
        for y0, y1 in ((20, 64), (76, 120)): slot(x, y0, y1)
        if i in (1, 3, 6, 8): slot(x, 133, 233 if i < 8 else 204)
        else: slot(x, 133, 176); (i < 8) and slot(x, 190, 233)
    P += [bevel(b, .22, 1, 40), slab(R(386, 210, 476, 238, 3), -.3, .1, 'frame', .06, .08)]; P += [slab(R(x0, y0, x1, y1, 4), -1.6, .05, 'frame', .2, .2) for x0, x1 in ((-8, 20), (492, 520)) for y0, y1 in ((26, 62), (202, 238))]
    P += [slab(R(x0, y0, x1, y1), -1.6, -.4, 'frame', .15, .16) for x0, x1 in ((-8, 18), (494, 520)) for y0, y1 in ((-8, 22), (68, 126), (132, 196), (242, 264))]+[slab(R(x0, y0, x1, y1), -1.6, -.3, 'frame', .1, .12) for x0, x1 in ((52, 116), (396, 460)) for y0, y1 in ((-8, 5), (251, 264))]
    return done('rustslots2', P, 64, 32)

# ---- plate with a hatch in a channel between two bent ribs (sflpanel5)
def hatchplate():
    scale(8, 64); q = 1.6; r_ = lambda *r: R(*[c*q for c in r]); P = [ground(64, 64, 1.1)]; b = plate('plate', r_(9, 9, 311, 311, 4), -3, 0, 'paint', .25); cut(b, plate('h', r_(111, -5, 206, 325), -.35, 1, 'paint', -.05)); P.append(bevel(b, .2, 1, 24))
    P += [slab(r_(114, 102, 203, 216, 3), -1, .05, 'frame', .18, .2)]+[slab(r_(138, y, 184, y+17, 2), -1, .08, 'frame', .12, .14) for y in (15, 288)]+[slab(r_(134, y, 183, y+5), -.2, .22, 'steel', .05, .06) for y in (106, 207)]
    for m in (0, 1):
        p = [((320-x if m else x)*q, y*q) for x, y in ((62, 60), (98, 99), (98, 219), (62, 258))]; P += [beam(a, c, 9, -.2, .22, 'frame', .1) for a, c in zip(p, p[1:])]
    P += [slab(r_(*r), -2, -.1, 'frame', .12, .16) for r in ((20, -8, 72, 6), (80, -8, 240, 6), (248, -8, 300, 6), (20, 314, 72, 328), (80, 314, 240, 328), (248, 314, 300, 328), (-8, 20, 6, 72), (-8, 80, 6, 240), (-8, 248, 6, 300), (314, 20, 328, 72), (314, 80, 328, 240), (314, 248, 328, 300))]
    return done('hatchplate', P+rivets([(x*q, y*q) for x in (40, 280) for y in (42, 280)], 0, .95, .2, 8), 64, 64)

# ---- ceiling lids in a deep rounded frame (ghoceiling1a, ghoceiling2a)
def sunk(w, h, r, lid):
    b = plate('body', rect(-3, -3, w+3, h+3), BACK, 0, 'frame'); cut(b, plate('h', R(*r, 14), -1.9, 1, 'dark', -.5)); return [bevel(b, .25, 1, 24), slab(R(*lid, 10), -3, -.85, 'paint', .4, .3)]
def ceilinglid():
    scale(5, 64); P = sunk(64, 64, (33, 33, 287, 287), (46, 46, 274, 274)); P += [slab(R(99, 114, 250, 207, 3), -1.2, -.6, 'paint', .12, .16), slab(R(232, 118, 252, 203, 2), -1.2, -.1, 'frame', .3, .2), slab(R(104, 128, 110, 193), -1, -.42, 'steel', .05, .06)]
    P += [slab(R(x, y, x+42, y+13, 2), -2, -.35, 'frame', .15, .16) for x in (70, 208) for y in (40, 267)]; return done('ceilinglid', P+rivets([(x, y) for x in (76, 246) for y in (76, 246)], -.85, .8, .2, 8), 64, 64)
def ceilinglid2():
    scale(5, 64); P = sunk(128, 64, (32, 32, 610, 284), (48, 48, 594, 268)); s = lambda r, a, m, c=2, t=.15: slab(R(*r, c), -1.4, a, m, t, .16)
    P += [s((105, 80, 586, 238), -.65, 'paint'), s((128, 98, 186, 222), -.3, 'steel'), s((224, 118, 322, 202), -.3, 'steel'), s((324, 82, 586, 114), -.15, 'paint'), s((324, 206, 586, 238), -.15, 'paint'), s((324, 114, 376, 206), -.15, 'paint'), s((402, 126, 420, 190), -.25, 'steel'), s((430, 130, 572, 186), -.4, 'accent'), s((566, 118, 584, 202), -.1, 'frame')]
    P += [slab(R(x, y, x+38, y+13, 2), -2, -.35, 'frame', .15, .16) for x in (90, 520) for y in (40, 267)]; return done('ceilinglid2', P+rivets([(350, 100), (350, 222), (400, 98), (400, 222), (72, 74), (72, 246)], -.15, .7, .2, 8), 128, 64)

# ---- trough with a jointed rod (insettrim)
def rodtrim():
    scale(10, 64); L = 640; col = lambda prof: loft('trough', [[(d, x/10, z) for x, d in prof] for z in (-1, 65)], 'paint')
    P = [col([(-10, -9), (-10, 0), (18, 0), (22, -.25), (52, -3.4), (100, -3.4), (118, -1.8), (140, -.2), (144, 0), (170, 0), (170, -9)])]; c = 7.6
    rod = lambda y0, y1, r, m: bevel(cyl('rod', (-1.95, c, 64-y1/10), Z, r, (y1-y0)/10, 14, m), .12, 1)
    P += [rod(-20, 104, 1.7, 'frame'), rod(104, 150, 1.05, 'steel'), rod(150, 372, 1.75, 'frame'), rod(372, 412, 1.05, 'steel'), rod(412, 520, 1.95, 'frame'), rod(520, 660, 1.7, 'frame')]
    P += [slab(R(98, 232, 126, 360, 3), -3.2, -.1, 'frame', .2, .2)]+[slab(R(x0, y0, x1, y1), -3, .1, 'frame', .12, .14) for x0, x1, y0, y1 in ((112, 124, 76, 156), (112, 124, 444, 524))]+[slab(R(30, y, 40, y+44, 2), -2.8, -.6, 'steel', .1, .1) for y in (228, 298)]
    return done('rodtrim', P+rivets([(x, y) for x in (9, 152) for y in (60, 320, 580)], 0, .4, .14, 7), 16, 64)
