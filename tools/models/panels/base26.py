# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Floors and ceilings, second part. They follow the 70/20/10 rule: calm plates first, then the gaps and clips that hold them, small
parts only in groups. Drawn like base9.py, x to the right and y down, F turns the pixels of the reference sheet into drawing units."""
import math
from base import *
from base6 import rivets
from base13 import pp
from base23 import slot
from walls import scale

F = 512/464
def r_(x0, y0, x1, y1, c=0): return R(x0*F, y0*F, x1*F, y1*F, c)
def f_(*pts): return poly(*[(x*F, y*F) for x, y in pts])

# ---- six-sided plates, each held by six bolts (recycfloor1_1_fin)
def hexplates():
    scale(8, 64); P = [ground(64, 64, 1.1)]; g = 5
    for cx, cy in [(165, y) for y in (126, 382)]+[(677, y) for y in (126, 382)]+[(x, y) for x in (421, -91) for y in (-2, 254, 510)]:
        P.append(slab(poly(*[(cx+a*(1-g/128), cy+b*(1-g/128)) for a, b in ((-170.7, 0), (-85.3, -128), (85.3, -128), (170.7, 0), (85.3, 128), (-85.3, 128))]), -2, 0, 'paint', .18, .2))
        P += rivets([(cx+a, cy+b) for a, b in ((-136, 0), (-70, -100), (70, -100), (136, 0), (70, 100), (-70, 100))], -.02, .95, .2, 8)
    return done('hexplates', P, 64, 64)

# ---- slotted plate in a frame with eight clamps (a_sen_techgrate_02_fin)
def clampgrate():
    scale(8, 64); P = [ground(64, 64, 1.7)]; b = plate('plate', r_(46, 50, 418, 414, 34), -4, -.1, 'paint', .4)
    for y in (72, 117, 163, 209, 258, 303, 345, 390):
        for x0, x1 in ((74, 220), (246, 392)): cut(b, plate('h', r_(x0, y-9, x1, y+9, 9), -1.5, 1, 'dark', -.3))
    P += [bevel(b, .24, 1, 40)]
    P += [slab(r_(*r, 3), -3, 0, 'frame', .14, .18) for r in ((176, -8, 290, 34), (174, 430, 292, 472), (-8, 176, 32, 290), (430, 176, 472, 290))]
    P += [slab(r_(*r, 2), -2, .16, 'steel', .16, .16) for r in ((142, -8, 176, 44), (290, -8, 324, 44), (142, 420, 176, 472), (290, 420, 324, 472), (-8, 140, 44, 174), (-8, 290, 44, 322), (420, 140, 472, 174), (420, 290, 472, 322))]
    for sx in (0, 1):
        for sy in (0, 1):
            q = [((464-x if sx else x)*F, (464-y if sy else y)*F) for x, y in ((-6, -6), (134, -6), (134, 30), (62, 34), (34, 62), (30, 132), (-6, 132))]
            P.append(slab(poly(*(q[::-1] if sx != sy else q)), -3, -.35, 'frame', .2, .2)); P.append(cyl('stud', (-.4, *p2(*[(464-34 if s else 34)*F for s in (sx, sy)])), X, 1.3, .35, 10, 'steel', 1.0))
    return done('clampgrate', P, 64, 64)

# ---- rubber mat in a steel frame, ribbed on two sides (stefloormat1)
def ribmat():
    scale(8, 64); b = body(64, 64, 'frame'); cut(b, plate('h', r_(13, 13, 451, 451, 3), -.8, 1, 'dark')); P = [bevel(b, .14, 1, 40), slab(r_(17, 17, 447, 447, 3), -1.5, -.32, 'paint', .1, .14)]
    P += [slab(f_((100, 17), (447, 17), (447, 366), (404, 366), (404, 64), (100, 64)), -.6, -.04, 'accent', .1, .12), slab(r_(136, 17, 244, 25), -.5, .1, 'frame', .06, .08), slab(r_(439, 212, 447, 322), -.5, .1, 'frame', .06, .08)]
    for k in range(17): P.append(beam((21*F, (68+k*20)*F), (71*F, (18+k*20)*F), 5, -.5, -.06, 'paint', .06))
    for k in range(19): P.append(beam(((25+k*20)*F, 445*F), ((73+k*20)*F, 397*F), 5, -.5, -.06, 'paint', .06))
    return done('ribmat', P, 64, 64)

# ---- four plates with round treads (sofloor3)
def discfloor():
    scale(8, 64); P = [ground(64, 64, 1.0)]
    for ox in (0, 232):
        for oy in (0, 232):
            P.append(slab(r_(ox+3, oy+3, ox+229, oy+229, 3), -2, 0, 'paint', .2, .22))
            P += [cyl('disc', (-.03, *p2((ox+x)*F, (oy+y)*F)), X, 2.05, .2, 14, 'paint', 1.6) for x in (53, 116, 179) for y in (53, 116, 179)]
            P += [cyl('disc', (-.03, *p2((ox+x)*F, (oy+y)*F)), X, 1.0, .17, 10, 'paint', .7) for x in (85, 148) for y in (85, 148)]
    return done('discfloor', P+[slab(r_(258, 20, 312, 33, 1), -.1, .1, 'accent', .05, .05)], 64, 64)

# ---- plain square tile between four strips (squaretile)
def studtile():
    scale(16, 32); P = [ground(32, 32, .9)]; P.append(slab(r_(16, 16, 448, 448, 3), -3, 0, 'paint', .35, .26))
    P += [slab(r_(*r), -2, -.12, 'frame', .08, .1) for r in ((118, -6, 344, 9), (118, 455, 344, 470), (-6, 118, 9, 344), (455, 118, 470, 344))]
    P += [cyl('stud', (-.03, *p2(x*F, y*F)), X, 1.15, .2, 12, 'paint', .75) for x in (75, 389) for y in (70, 392)]
    return done('studtile', P+[slab(r_(190, 376, 276, 416, 2), -.1, .12, 'steel', .06, .08)], 32, 32)

# ---- plain tile (ghotile1)
def eventile():
    scale(16, 32); return done('eventile', [ground(32, 32, .7), slab(r_(4, 4, 460, 460, 3), -3, 0, 'paint', .25, .28)], 32, 32)

# ---- plate with sixty cross slots in a light frame (sflgrate3)
def slotfloor():
    scale(8, 64); b = body(64, 64)
    for i, (x0, x1) in enumerate(((27, 110), (136, 219), (245, 328), (354, 437))):
        for k in range(15):
            s = 37 if k in (0, 14) else 8 if k in (1, 13) else 0; slot(b, (x0+(s if i == 0 else 0))*F, (28+29*k-4.5)*F, (x1-(s if i == 3 else 0))*F, (28+29*k+4.5)*F, 2.4)
    return done('slotfloor', [b]+[slab(R(*r), -1, .16, 'frame', .1, .1) for r in ((-9, -9, 521, 6), (-9, 506, 521, 521), (-9, 6, 6, 506), (506, 6, 521, 506))], 64, 64)

# ---- heavy plate locked in by bars and corner clips (sflpanel4)
def lockplate():
    scale(8, 64); P = [ground(64, 64, 1.5), slab(r_(27, 27, 436, 436, 3), -3, 0, 'paint', .3, .26)]
    for x0, y0, x1, y1 in ((114, 4, 350, 20), (48, -8, 108, 9), (357, -8, 418, 9), (8, 14, 108, 21), (357, 14, 456, 21)):
        m = 'frame' if y0 != -8 else 'steel'; top = {4: -.25, -8: .12, 14: -.45}[y0]
        for t in range(4): P.append(slab(r_(*[(x0, y0, x1, y1), (464-y1, x0, 464-y0, x1), (464-x1, 464-y1, 464-x0, 464-y0), (y0, 464-x1, y1, 464-x0)][t]), -2, top, m, .1, .12))
    return done('lockplate', P, 64, 64)

# ---- plate with a notched rim and fields of fine holes (ghofloor1c)
def holeplate():
    scale(8, 64); n = 9; e = [(40, 13)]
    side = [(174-n, 13), (174, 13+n), (182, 13+n), (182+n, 13), (274-n, 13), (274, 13+n), (282, 13+n), (282+n, 13), (424, 13)]; q = e+side; ring = []
    for t in range(4): ring += [(x, y) if t == 0 else (464-y, x) if t == 1 else (464-x, 464-y) if t == 2 else (y, 464-x) for x, y in q]
    P = [ground(64, 64, 1.0), slab(f_(*ring), -3, 0, 'paint', .22, .22)]
    for a in (91, 323):
        for r in ((a, 2, a+48, 21), (a, 443, a+48, 462), (2, a, 21, a+48), (443, a, 462, a+48)): P.append(slab(r_(*r, 1), -.8, .14, 'frame', .08, .1))
    return done('holeplate', P, 64, 64)

# ---- sunk lid with a rounded rim (reactorwalk1a)
def trayplate():
    scale(8, 32); b = plate('b', rect(-3, -3, 67, 35), BACK, -.5, 'frame'); P = [b]; t = plate('t', r_(10, 14, 452, 217, 22), -2, .1, 'paint', .35); cut(t, plate('h', r_(32, 33, 426, 198, 8), -.75, 1, 'paint', -.35)); P.append(bevel(t, .24, 1, 24))
    P += [slab(r_(38, y, 78, y+11, 3), -1, -.45, 'frame', .1, .12) for y in (39, 180)]
    return done('trayplate', P+[slab(r_(395, 72, 420, 162, 3), -1, -.35, 'steel', .16, .14)], 64, 32)

# ---- two plates with fields of oval dimples, joined by hinges (cavfloorflat1)
def hingeplate():
    scale(4, 64); P = [ground(128, 64, 1.1)]
    P += [slab(r_(*r), -2, -.3, 'frame', .12, .14) for r in ((-8, -8, 472, 11), (-8, 221, 472, 240), (-8, 11, 13, 221), (451, 11, 472, 221))]
    for x0, x1 in ((16, 226), (237, 448)): P.append(slab(r_(x0, 14, x1, 218, 2), -3, 0, 'paint', .22, .24))
    P += [slab(r_(218, y, 245, y+22, 1), -1, .2, 'steel', .14, .14) for y in (6, 204)]+[slab(r_(x, y, x+20, y+11), -.2, .16, 'frame', .08, .1) for x in (191, 253) for y in (19, 201)]
    return done('hingeplate', P, 128, 64)
