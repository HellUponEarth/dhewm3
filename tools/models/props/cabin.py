# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The old airlock door (leaf, frame, both in one), storage shelf, guide stand of the lifts and the corner console."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc, screws, tube
from airlock import bolt
from station import F, H, W, round_
from delta import both, halfx

OUT_, NEG = (0, -1, 0), (0, 0, -1)
def tilted(cx, cz, a, l, w, r=.6): c, s = math.cos(a), math.sin(a); return [(cx+c*u-s*v, cz+s*u+c*v) for u, v in rr(-l/2, -w/2, l/2, w/2, r, 4)]
def circle(cx, cz, r, n=56): return [(cx+r*math.cos(t), cz+r*math.sin(t)) for t in round_(n)]
SLOTS = [(44, 50.9, math.radians(135)), (44, 107.9, math.radians(45))]

# ---- leaf, x > 0 half, both faces ----
def leaf_parts(wheel):
    P = []; C = lambda q, y: F(q, y, -12, 'dark', 0)
    slot = lambda k, g=0: tilted(*SLOTS[k], 24.2+g, 12.2+g, .8)
    core = F([(-3, .1), (53.8, .1), (53.8, 30.1), (63.8, 40.1), (63.8, 127.9), (-3, 127.9)], .5, -5.8, 'dark', 0); cut(core, C(slot(0), -3), C(slot(1), -3), C(circle(0, 79.5, 17.4), -3 if wheel else 3)); P.append(core)
    # armour: one plate below, three above, with gaps between them
    low = F([(-3, .2), (53.7, .2), (53.7, 29.9), (61.6, 37.8), (-3, 37.8)], -5, -7.5, 'frame', 0); cut(low, C(rr(-6, 5, 21, 33, 1.2), -6.8), C(rr(27, 5, 48, 26, 1.2), -6.8)); P.append(bevel(low, .25, 3, 30))
    P += [F(rr(-5, 6, 20, 32, .8), -6.4, -7.2, 'frame', .15, 2, .3), F(rr(28, 6, 47, 25, .8), -6.4, -7.2, 'frame', .15, 2, .3)]+[F(rr(30, 8.6+k*3, 45, 9.8+k*3, .5), -7.1, -7.55, 'dark', .08, 1) for k in range(5)]
    P += [F(rr(2.5, 15.6, 17.5, 21.6, .3), -7.1, -7.5, 'lamp', .06, 1), F(rr(3.3, 16.4, 7.3, 20.8, .2), -7.45, -7.65, 'accent', .04, 1)]+[F([(8.6+k*2.6, 16.6), (10+k*2.6, 16.6), (11.4+k*2.6, 20.6), (10+k*2.6, 20.6)], -7.45, -7.65, 'accent', .03, 1) for k in range(3)]
    up = [([(-3, 38.6), (62.4, 38.6), (63.7, 40.0), (63.7, 65.4), (-3, 65.4)], 0), ([(-3, 66.2), (63.7, 66.2), (63.7, 92.6), (-3, 92.6)], None), ([(-3, 93.4), (63.7, 93.4), (63.7, 127.8), (-3, 127.8)], 1)]
    for q, k in up:
        o = F(q, -5, -7.5, 'paint', 0); cut(o, C(circle(0, 79.5, 20.6), -1), *([C(slot(k, 4.4), -1)] if k is not None else [C(rr(46, 69, 70, 90, 1), -6.6)])); P.append(bevel(o, .25, 3, 30))
    # rims of the slots, rails in them, locking bars
    for k, (cx, cz, a) in enumerate(SLOTS):
        r = F(slot(k, 4.0), -3.4, -7.85, 'accent', 0); cut(r, C(slot(k), 1)); P.append(bevel(r, .22, 3, 30)); c, s = math.cos(a), math.sin(a); at = lambda u, v: (cx+c*u-s*v, cz+s*u+c*v); B = lambda u, v, l, w: tilted(*at(u, v), a, l, w, .3)
        P += [F(B(0, v, 23.4, 1.3), -2.8, -4.4, 'steel', .15) for v in (-4.6, 4.6)]+[F(B(-3, 0, 16, 6.6), -2.8, -6.2, 'frame', .3, 3, .4), F(B(-3, 0, 12.5, 3.6), -6, -6.8, 'steel', .2, 2, .3), F(B(8.4, 0, 6.6, 4.6), -2.8, -6.6, 'steel', .4, 3, .3)]
        P += [F(B(u, 0, .7, 7.6), -5.6, -6.6, 'steel', .1, 1) for u in (-9, 3)]+[bolt((*[at(u, v)[0]], -7.8, at(u, v)[1]), OUT_, .5, .3) for u in (-13.1, 0, 13.1) for v in (-7.1, 7.1)]
    # wheel in its well
    r = F(circle(0, 79.5, 20.2), -3.4, -7.9, 'accent', 0); cut(r, C(circle(0, 79.5, 17.3), 1)); P.append(bevel(r, .25, 3, 30))
    if wheel:
        ring = F(circle(0, 79.5, 14.6), -5.4, -7.7, 'steel', 0); cut(ring, C(circle(0, 79.5, 12.2), 1)); P.append(bevel(ring, .5, 4, 30))
        P += [disc((0, -2.8, 79.5), OUT_, 16.4, .8, 'frame', .15, 56), disc((0, -3.4, 79.5), OUT_, 5.2, 3.4, 'accent', .5, 40), disc((0, -6.6, 79.5), OUT_, 2.8, 1.1, 'steel', .25, 6)]
        for t in round_(6, math.pi/6): P += [F(tilted(9*math.cos(t), 79.5+9*math.sin(t), t, 8.6, 2.0, .5), -5.2, -7.1, 'steel', .35, 3), F(tilted(13.4*math.cos(t), 79.5+13.4*math.sin(t), t, 1.6, 3.2, .4), -6, -7.85, 'frame', .15)]
    else:   # the moving leaf has a porthole, players see through it into the lock
        tb = F(circle(0, 79.5, 17.2), .3, -7.3, 'frame', 0); cut(tb, C(circle(0, 79.5, 14.6), 5)); P.append(bevel(tb, .3, 3, 30)); tb = F(circle(0, 79.5, 15.2), .3, -3.2, 'steel', 0); cut(tb, C(circle(0, 79.5, 13.4), 5)); P.append(bevel(tb, .25, 3, 30))
        P += [bevel(cyl('bar', (-1, -1.6, 79.5+z), X, .55, 15, 14, 'steel'), .1, 1) for z in (-5, 5)]+[F(tilted(15.9*math.cos(t), 79.5+15.9*math.sin(t), t, 2.6, 2.2, .4), -7, -7.8, 'steel', .2) for t in round_(8, math.pi/8)]
    P += [bolt((18.8*math.cos(t), -7.85, 79.5+18.8*math.sin(t)), OUT_, .5, .06, 'steel', 'socket') for t in round_(12, math.pi/12)]
    # bearing plate at the edge, hatch screws, stiffening ribs
    P += [F(rr(47, 70, 63.2, 89, .8), -6.4, -7.4, 'frame', .2, 3, .3)]+[F(rr(49, 72.4+k*3.3, 61.4, 74.2+k*3.3, .7), -7.3, -7.75, 'steel', .12, 2) for k in range(5)]
    P += [bolt((x, -7.45, z), OUT_, .6, .4) for x, z in ((3, 41.4), (24, 41.4), (60.6, 42.6), (60.6, 63), (3, 124.8), (24, 124.8), (60.6, 124.8), (60.6, 96), (28, 68.6), (28, 90.2), (44, 68.6), (44, 90.2), (24, 2.8), (51, 2.8), (51, 28.6), (24, 35.4))]
    P += [F(rr(27, 75, 41, 84, 1), -7.3, -7.8, 'paint', .2, 3), F(rr(30, 78.6, 38, 80.4, .8), -7.7, -7.95, 'dark', .08, 1)]
    P += [bevel(cyl('pin', (x, -7.3, 32.6), OUT_, 1.4, .55, 24, 'accent'), .12, 2) for x in (24.2, 51)]
    return both(P, 0)
def leaf(): return halfx(join('airdoor', leaf_parts(False)))

# ---- frame, x > 0 half ----
OUTER = [(-3, -20), (64, -20), (64, 0), (96, 32), (96, 128), (64, 160), (-3, 160)]
def frame_parts():
    P = []; n = Vector((1, 1))/math.sqrt(2)
    # half depth to the middle: a grooved ring behind, striped armour in front
    def ringed(out, y0, y1, m, e, gap=0):
        o = F(out, y0, y1, m, 0); cut(o, F([(-9, gap), (54-gap, gap), (54-gap, 30.4-gap*.4), (64-gap, 40.4-gap*.4), (64-gap, 118+gap*.4), (54+gap*.4, 128-gap), (-9, 128-gap)], 3, -20, 'dark', 0)); return bevel(o, e, 3, 30) if e else o
    P += [ringed(OUTER, .5, -8.4, 'frame', .3, 0), ringed(inset(OUTER, 1.4), -8, -10.2, 'dark', 0, 0)]
    # the slot in which the leaf runs up: top channel between the two faces stays open, as in the original
    seg = [[(-3, -19.8), (63.8, -19.8), (63.8, -.6), (63.2, -.1), (-3, -.1)], [(64.2, .4), (95.8, 32), (95.8, 45.6), (64.2, 45.6), (64.2, 40), (54.2, 30), (54.2, .4)], [(64.2, 46.2), (95.8, 46.2), (95.8, 111.8), (64.2, 111.8)],
        [(64.2, 112.4), (95.8, 112.4), (95.8, 127.9), (64.0, 159.7), (42.4, 159.7), (42.4, 128.2), (54.2, 128.2), (64.2, 118.2)], [(-3, 128.2), (41.8, 128.2), (41.8, 159.8), (-3, 159.8)]]
    C = lambda q, y: F(q, y, -20, 'dark', 0)
    sock = [tilted(69.6, 21.0, math.radians(45), 17.6, 10.4, 1.0), tilted(69.6, 138, math.radians(-45), 17.6, 10.4, 1.0)]
    cuts = {0: [C(rr(6, -15.6, 58, -4.6, 1), -15)], 1: [C(sock[0], -11), C([(70, 38.6), (92, 38.6), (92, 43), (70, 43)], -15)], 2: [C(rr(68.6, 50, 92.4, 108, 1.2), -14.4)], 3: [C(sock[1], -11), C(rr(70, 115, 92, 119.4, .6), -15)], 4: [C(rr(-9, 137.6, 32, 153, 1.2), -13.4)]}
    for k, q in enumerate(seg): o = F(q, -9.8, -15.8, 'paint', 0); cut(o, *cuts[k]); P.append(bevel(o, .35, 3, 28))
    # sockets of the locking bars
    for k, (cz, a) in enumerate(((21.0, 45), (138, -45))):
        a = math.radians(a); c, s = math.cos(a), math.sin(a); at = lambda u, v: (69.6+c*u-s*v, cz+s*u+c*v); B = lambda u, v, l, w, r=.3: tilted(*at(u, v), a, l, w, r); w = 1 if k == 0 else -1
        r = F(B(0, 0, 19.2, 12.0, 1.4), -13, -16.0, 'frame', 0); cut(r, C(B(0, 0, 15.6, 8.4, .8), 0)); P.append(bevel(r, .25, 3, 30))
        P += [F(B(0, v, 15, 1.6), -10.6, -13.6, 'steel', .25, 3) for v in (-3, 3)]+[F(B(u, 0, 2.0, 5), -10.6, -12.8, 'frame', .2) for u in (-5, 0, 5)]+[bolt((at(u, v)[0], -15.95, at(u, v)[1]), OUT_, .5, .3) for u in (-8.7, 8.7) for v in (-5.1, 5.1)]
    # control column: panel surround, blank panel behind the game's screen, light strip, hatch
    fr = F(rr(68.9, 55.6, 85.8, 79.4, .8), -14, -16.4, 'frame', 0); cut(fr, C(rr(70.2, 57.6, 84.3, 77.4, .3), -15.7)); P.append(bevel(fr, .2, 3, 30)); P += [F(rr(70, 57.4, 84.5, 77.6, .2), -15.2, -15.9, 'dark', .05, 1)]
    P += [F(rr(86.2, 55.6, 91.6, 95.4, .8), -14, -16.1, 'frame', .25, 3), F(rr(87.2, 57.4, 90.3, 93.6, .3), -15.8, -16.3, 'dark', .06, 1)]+[F(rr(86.4, z, 91.4, z+1.2, .2), -15.9, -16.9, 'steel', .15) for z in (56, 74.9, 93.8)]
    P += [F(rr(69.4, 81, 85.2, 95.2, .8), -14, -15.6, 'frame', .2, 3, .3)]+[F(rr(71.4, 83.4+k*2.6, 83.2, 84.6+k*2.6, .5), -15.5, -15.95, 'dark', .08, 1) for k in range(4)]
    P += [F(rr(69.4, 97, 91.6, 107, .8), -14, -15.4, 'frame', .2, 3, .3), F(rr(71.6, 99.4, 80, 104.6, .3), -15.3, -15.7, 'lamp', .06, 1), F(rr(82.6, 99, 89.6, 105, .5), -15.3, -15.75, 'dark', .1), bevel(cyl('knob', (86.1, -15.7, 102), OUT_, 1.7, .8, 28, 'accent'), .2, 3), F(rr(69.4, 50.8, 91.6, 54.4, .6), -14, -15.5, 'frame', .15)]
    # head: lamp housing with fins, valve row in the foot
    P += [F(rr(-5, 141.4, 30.6, 148.2, .8), -12.8, -16.2, 'frame', .25, 3), F(rr(-5, 142.8, 29.6, 146.8, .3), -16.0, -16.35, 'dark', .05, 1), W([(-13, 148.6), (-17.2, 148.6), (-17.4, 149.2), (-13, 150.6)], -5, 31, 'frame', .15)]
    P += [F(rr(x, 138.2, x+1.2, 152.4, .3), -13, -15.4, 'steel', .12) for x in (3, 9, 15, 21, 27)]+[F(rr(x, 141.0, x+1.0, 148.4, .2), -16, -17.0, 'steel', .15) for x in (9.6, 19.8, 29.8)]
    P += [F(rr(7, -14.6, 57, -5.6, .8), -13, -15.3, 'frame', .2, 3, .3)]+[F(rr(9.4+k*4.8, -13, 11.6+k*4.8, -7.2, .8), -15.2, -15.65, 'dark', .1) for k in range(10)]
    # inner lining with wiper seals and floor plate
    lin = [(54.2, 0), (54.2, 30), (64.2, 40), (64.2, 118), (54.2, 128)]
    P += [F([(x-.5, z) for x, z in lin]+[(x+1.4, z) for x, z in lin[::-1]], y0, y0-1.2, 'rubber', .15) for y0 in (-8.6, -13.2)]
    P += [H(rr(-3, -15.4, 53.6, -8.8, .3), -.5, .25, 'steel', .1)]+[H(rr(2+k*3.1, -14.2, 3+k*3.1, -10, .4), .1, .45, 'steel', .1, 1) for k in range(16)]
    # hoses at the corners, bolts
    P += [tube('hose', [(93, -15.4, 36), (93, -17.2, 34), (84, -17.2, 24.6), (77, -17.2, 17.6), (74.5, -15.4, 15)], .75, 'rubber', 1.2, 12), tube('hose', [(93, -15.4, 124), (93, -17.2, 126), (84, -17.2, 135.4), (77, -17.2, 142.4), (74.5, -15.4, 145)], .75, 'rubber', 1.2, 12)]
    P += [F(tilted(84, z, a, 2.2, 3.6, .3), -15.2, -18.2, 'steel', .2) for z, a in ((24.6, .785), (135.4, -.785))]
    P += [bolt((x, -15.75, z), OUT_, .7, .45) for x, z in ((3, -17.6), (32, -17.6), (61.4, -17.6), (61.4, -2.4), (32, -2.4), (57, 4), (57, 27), (93.4, 43.6), (67, 43.6), (66.4, 48.4), (93.6, 48.4), (66.4, 80), (93.6, 80), (66.4, 109.6), (93.6, 109.6), (93.4, 114.6), (67, 116), (57, 157.4), (57, 131), (45, 157.4), (45, 131), (39.4, 157.4), (39.4, 130.6), (20, 157.4), (20, 130.6), (3, 157.4), (3, 130.6))]
    # broad outer edge: ribs across the depth
    P += [H([(95.4, -9), (96.0, -9), (96.0, 1), (95.4, 1)], z, z+2, 'steel', .1, 1) for z in (40, 80, 120)]
    return both(P, 0)
def frame(): return halfx(join('airdoorfrm', frame_parts()))
def master(): return halfx(join('airdoormaster', leaf_parts(True)+frame_parts()))
def hazard(v, P, pc):
    """the diagonals on the frame's faces; the leaf between them keeps its own paint"""
    import numpy as np
    x, y, z = P.T; f = np.abs(y) > 8.3; on = f & (np.abs(y) > 15.3) & (np.modf((np.abs(x)+z)/22.6+30)[0] < .5); grey, stripe = ((.045, .048, .042), (.12, .075, .022)) if v else ((.17, .165, .15), (.60, .20, .018))
    return np.where(on[:, None], np.array(stripe, 'f4'), np.where(f[:, None], np.array(grey, 'f4'), np.asarray(pc, 'f4')))
def frame_lights():
    q = lambda m, x0, x1, y, z0, z1, uv: (m, (x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1), uv); U = ((0, 0), (1, 0), (1, 1), (0, 1)); V = ((0, 0), (0, 1), (1, 1), (1, 0))
    for s in (-1, 1):   # corners always counter-clockwise as seen from outside
        for k in (-1, 1): a, b = sorted((k*87.5, k*90)); yield q('textures/base_door/doorlight', *((a, b) if s < 0 else (b, a)), s*16.5, 58, 93, V)
        yield q('textures/base_door/doorlamp', s*29, -s*29, s*16.5, 143.5, 146, U); yield q('textures/sfx/flare_cv' if s < 0 else 'textures/sfx/flare_cv2', s*25.5, -s*25.5, s*18.5, 144.4, 144.9, U)
    yield q('textures/common/entitygui2', 70.5, 84, -16.5, 58, 77, U); yield q('textures/common/entitygui', -70.5, -84, 16.5, 58, 77, U)
LEAF = [([(-8, 0), (8, 0), (8, 30), (-8, 30)], -54, 54), ([(-8, 30), (8, 30), (8, 128), (-8, 128)], -64, 64)]
FRAME = [((-64, -16, -20), (64, 16, 0)), ((-64, -16, 135), (64, 16, 160)), ((-64, -16, 128), (64, -8, 135)), ((-64, 8, 128), (64, 16, 135))]+[((a, -16, z0), (b, 16, z1)) for c, d, z0, z1 in ((54, 68, 0, 34), (64, 96, 30, 130), (64, 80, 130, 146), (64, 80, 14, 30)) for a, b in ((c, d), (-d, -c))]
MASTER = LEAF+FRAME

# ---- storage shelf: 32 x 104 x 122, boards on four posts ----
def shelf():
    P = []
    for x in (-18, 18):
        for y in (-52, 50):
            s, t = math.copysign(1, x), math.copysign(1, y)   # angle posts with a row of slots
            for q in ([(x+s*2, y+t*2), (x-s*1.9, y+t*2), (x-s*1.9, y+t*1.55), (x+s*1.55, y+t*1.55), (x+s*1.55, y-t*1.9), (x+s*2, y-t*1.9)],):
                o = H(q if s*t > 0 else q[::-1], .4, 122, 'paint', 0); cut(o, *[H(rr(x-s*.2-.35, y+t*1.8-1, x-s*.2+.35, y+t*1.8+1, .2), z, z+1.5, 'dark', 0) for z in range(6, 120, 6)], *[H(rr(x+s*1.8-1, y-t*.2-.35, x+s*1.8+1, y-t*.2+.35, .2), z, z+1.5, 'dark', 0) for z in range(6, 120, 6)]); P.append(bevel(o, .08, 1, 30))
            P += [H(rr(x-s*1.9-.0 if 0 else min(x+s*1.4, x-s*1.2), min(y+t*1.4, y-t*1.2), max(x+s*1.4, x-s*1.2), max(y+t*1.4, y-t*1.2), .2), .4, 2.4, 'frame', .15), H(rr(x-6+0, y-6, x+6, y+6, .8), -.02, .5, 'frame', .15), H(rr(x-1.7, y-1.7, x+1.7, y+1.7, .3), 121.2, 122.3, 'rubber', .2, 3)]+[bolt((x+a, y+b, .5), Z, .65, .45) for a in (-4.3, 4.3) for b in (-4.3, 4.3)]
    for z in (16, 48, 80, 112):
        tray = H(rr(-19, -53, 19, 51, .4), z, z+4, 'frame', 0); cut(tray, H(rect(-18.3, -52.3, 18.3, 50.3), z-1, z+3.45, 'dark', 0)); P.append(bevel(tray, .18, 2, 30))
        top = H(rr(-18.5, -52.5, 18.5, 50.5, .4), z+3.3, z+3.95, 'paint', 0); cut(top, *[H(rect(-18, y-.12, 18, y+.12), z+3.8, z+5, 'dark', 0) for y in (-26.9, -1, 24.9)]); P.append(bevel(top, .05, 1, 30))
        P += [H(rr(-18.2, y-1, 18.2, y+1, .2), z+.6, z+3.4, 'frame', .12) for y in (-34, -1, 32)]+[F(rr(x-3.4, z-1.6, x+3.4, z+4.6, .4), t*(51.9 if t > 0 else 53.9)-(-0), t*(51.9 if t > 0 else 53.9)+t*.35, 'frame', .1) for x in (-16.2, 16.2) for t in (-1, 1)]
        P += [bolt((x, y, zz), (0, 1 if y > 0 else -1, 0), .5, .35) for x in (-18, -14.4, 14.4, 18) for y in (-54.2, 52.2) for zz in (z-.4, z+3.4)]
        for s in (-1, 1):   # bin labels in rails on the long edges
            P += [W(rr(y-5, z+.7, y+5, z+3.3, .15), *sorted((s*18.9, s*19.2)), 'steel', .05, 1) for y in (-40, -14, 12, 38)]+[W(rr(y-4.5, z+1.05, y+4.5, z+2.95, .1), *sorted((s*19.1, s*19.3)), 'lamp', .02, 1) for y in (-40, -14, 12, 38)]
    for y in (-53.4, 51.4):   # cross braces on the narrow sides
        for s in (-1, 1): P += [bevel(cyl('brace', (s*17, y+s*.25, 21), Vector((-s*34, 0, 90)).normalized(), .42, math.hypot(34, 90), 12, 'steel'), .05, 1)]
        P += [disc((0, y-.6 if y < 0 else y+.6, 66), (0, 1 if y > 0 else -1, 0), 1.5, .35, 'steel', .1, 24), bolt((0, y-.9 if y < 0 else y+.9, 66), (0, 1 if y > 0 else -1, 0), .5, .3)]
    return join('shelf', P)
SHELF = [((-19, -53, z), (19, 51, z+4)) for z in (16, 48, 80, 112)]+[((x, y, 0), (x+4, y+4, 122)) for x in (-20, 16) for y in (-54, 48)]

# ---- guide stand of the lifts: the game's screen stands at 21 degrees ----
def stand():
    P = [W([(0, -10.8), (16, -10.8), (16, -1.6), (12.6, 4), (4.2, 4), (0, .6)], -21.6, 21.6, 'frame', .35, 3)]
    P += [W([(-.05, -10.6), (16.1, -10.6), (16.1, -1.4), (12.7, 4.2), (4.1, 4.2), (-.05, .8)], *sorted((s*14.6, s*21.9)), 'paint', .3, 3) for s in (-1, 1)]+[W([(-.15, -9.4), (.4, -9.4), (.4, -.4), (-.15, -.4)], -13.2, 13.2, 'paint', .1)]
    P += [F(rr(-11.6+k*3.4, -7.8, -10+k*3.4, -2.2, .7), 0, -.3, 'dark', .08, 1) for k in range(8)]+[bolt((s*x, 0, z), OUT_, .55, .4) for s in (-1, 1) for x in (16.2, 20.4) for z in (-9, -.9)]+[bolt((s*18.2, y, 4.15), Z, .55, .35) for s in (-1, 1) for y in (6, 11)]
    col = F(rr(-6.8, 3.6, 6.8, 33, .6), 13.4, 7.2, 'frame', .3, 3); P += [col, F(rr(-4.4, 6, 4.4, 29.6, .8), 7.6, 6.7, 'paint', .15), F(rr(-4.4, 6, 4.4, 29.6, .8), 13, 13.9, 'paint', .15)]
    P += [F(rr(-3.2, 21.6, 3.2, 28, .4), 6.9, 6.35, 'dark', .1), F(rr(-3.2, 8, 3.2, 19.8, .4), 6.9, 6.5, 'frame', .1)]+[F(rr(-2.4, 9.2+k*1.9, 2.4, 10.1+k*1.9, .3), 6.6, 6.3, 'dark', .06, 1) for k in range(5)]+[F(rr(-2.2, 23, 2.2, 26.6, .3), 6.5, 6.15, 'lamp', .05, 1)]
    P += [H(rr(-9, 4.8, 9, 15.2, 1), 3.8, 5.6, 'frame', .3, 3)]+[bolt((s*7.8, y, 5.55), Z, .5, .4) for s in (-1, 1) for y in (6, 14)]
    P += [tube('cable', [(s*5, 13.6, 4), (s*6.2, 14.9, 7), (s*6.4, 14.9, 18), (s*6.4, 14.8, 30), (s*9, 13.6, 34)], .5, 'rubber', 1, 12) for s in (-1, 1)]+[F(rr(-7.4, z, 7.4, z+1.2, .2), 13.2, 15.6, 'steel', .15) for z in (12, 24)]
    # fork
    f = F([(-6.6, 27.9), (6.6, 27.9), (13.3, 33), (13.3, 53.4), (-13.3, 53.4), (-13.3, 33)], 14.6, 10.4, 'frame', 0); P.append(F([(-6.6, 27.9), (6.6, 27.9), (12, 32), (-12, 32)], 11, 7.4, 'frame', .35, 3)); cut(f, F(rr(-8.6, 32.4, 8.6, 37.2, .8), 20, 0, 'dark', 0)); P.append(bevel(f, .35, 3, 30))
    P += [F([(s*7.6, 29.6), (s*12.6, 33.4), (s*12.6, 50), (s*9.6, 50), (s*9.6, 34.4), (s*7.6, 31.2)][::s], 14.2, 15.3, 'paint', .18) for s in (-1, 1)]+[F(rr(-8, 39.4, 8, 50, 1), 14.2, 15.5, 'dark', .15)]+[F(rr(-6.8, 40.6+k*1.8, 6.8, 41.6+k*1.8, .4), 15.3, 15.8, 'frame', .1, 1) for k in range(5)]
    P += [bevel(cyl('pivot', (s*13.0, 12.5, 35.2), (s, 0, 0), 1.7, 1.1, 28, 'steel'), .2, 2) for s in (-1, 1)]+[bolt((s*14, 12.5, 35.2), (s, 0, 0), .7, .3) for s in (-1, 1)]+[bolt((s*11.1, 15.2, z), Y, .45, .3) for s in (-1, 1) for z in (36, 48.6)]
    # screen housing along the slope of the game's panel (y 3.4 at z 37.5, y 9.6 at z 60.7)
    d = Vector((0, 6.2, 23.2)).normalized(); fr = Matrix((Vector(X), d, Vector(X).cross(d))).transposed().to_4x4(); fr.translation = Vector((0, 3.4, 37.5)); L = math.hypot(6.2, 23.2)
    body = H(rr(-14, 0, 14, L, .8), -4.4, .05, 'frame', 0); cut(body, H(rr(-11.6, 2.2, 11.6, L-2.0, .4), -.62, 3, 'dark', 0)); q = [bevel(body, .3, 3, 30), H(rr(-11.7, 2.1, 11.7, L-1.9, .2), -1.4, -.5, 'screen', 0)]
    q += [H(rr(-12.6, 1, 12.6, L-1, .8), -5.4, -4.2, 'paint', .25, 3)]+[bolt((s*12.8, y, .02), Z, .36, .1, 'steel', 'socket') for s in (-1, 1) for y in (1.3, L/2, L-1.2)]+[H(rr(-3, .5, 3, 1.6, .3), 0, .2, 'steel', .05, 1), H(rr(7.6, .6, 8.8, 1.5, .3), 0, .22, 'accent', .05, 1)]
    P += moved(q, fr); P += [W([(9.4, 60.6), (6.0, 61.6), (5.6, 61.2), (9.0, 60.2)], -13.8, 13.8, 'frame', .1)]+[W([(9.6, 57.4), (13.4, 55.6), (13.4, 53), (8.8, 53)], s*8-1, s*8+1, 'steel', .2) for s in (-1, 1)]
    return join('elevguistand', P)
def stand_screen(): U = ((0, 0), (1, 0), (1, 1), (0, 1)); yield ('textures/common/entitygui', (-11.1, 3.9, 40.2), (11.1, 3.9, 40.2), (11.1, 8.8, 58.4), (-11.1, 8.8, 58.4), U)

# ---- corner console: modelled facing -y, x > 0 half, then turned into the corner by the caller's frame ----
def wing(P, a, b, up, w):
    """frame on a sloping field: u from a to b, v towards up, n outwards"""
    a, b, up = Vector(a), Vector(b), Vector(up); u = (b-a).normalized(); n = u.cross(up-a).normalized(); v = n.cross(u); m = Matrix((u, v, n)).transposed().to_4x4(); m.translation = a; return m
def console():
    P = []; poly = lambda q, z0, z1, m, e=.2, tp=0: H(q, z0, z1, m, e, 3, tp)
    P += [poly([(0, -19.4), (25.2, -19.4), (45, 0), (0, 45)], .2, 5, 'dark', .2), poly([(0, -19.0), (25.0, -19.0), (44.6, .0), (0, 44.6)], 4.8, 28.4, 'frame', .3), poly([(0, -33.8), (11.2, -33.8), (25.4, -19.8), (45.1, 0), (0, 45.1)], 28.2, 31.6, 'paint', .4), poly([(0, -33.95), (11.3, -33.95), (25.5, -19.9), (24.8, -19.2), (10.9, -33.1), (0, -33.1)], 28.9, 31.0, 'rubber', .2)]
    ln = lambda *p: loft('b', [[(*q, z) for q in r] for z, r in p], 'frame')
    P += [bevel(loft('hump', [[(0, -13.9, 31.4), (25.3, -19.6, 31.4), (45, 0, 31.4), (0, 45, 31.4)], [(0, -5.6, 36), (31, -14, 36), (45, 0, 36), (0, 45, 36)], [(0, 2.9, 56), (38.1, -7, 56), (45, 0, 56), (0, 45, 56)]], 'frame'), .25, 3, 25)]
    # knee side: cable box, vents, kick plate
    P += [F(rr(1, 7, 10.6, 25.6, .8), -18.6, -20.0, 'paint', .25), F(rr(12.2, 7, 23.4, 25.6, .8), -18.6, -20.0, 'paint', .25)]+[F(rr(2.6, 9+k*2.2, 9, 10+k*2.2, .4), -19.9, -20.25, 'dark', .08, 1) for k in range(7)]+[bolt((x, -20, z), OUT_, .5, .35) for x in (13.4, 22.2) for z in (8.2, 24.4)]+[F(rr(15, 13, 20.6, 19.6, .5), -19.9, -20.5, 'frame', .15), F(rr(16.2, 15.6, 19.4, 17, .5), -20.4, -20.9, 'steel', .2)]
    # writing edge: keyboard, pads
    key = lambda x, y, w, d, m='dark', h=.35: H(rr(x, y, x+w, y+d, .18, 2), 31.9, 32+h, m, .1, 1)
    P += [H(rr(-9, -32, 9, -21.4, .7), 31.4, 32.0, 'frame', .15), H(rr(11.2, -29.6, 15, -22, .6), 31.4, 31.95, 'dark', .1)]
    for r in range(5): P += [key(-8.2+k*1.5+(r % 2)*.3, -31+r*1.7, 1.25, 1.4, 'accent' if (r, k) in ((4, 0), (0, 9)) else 'dark') for k in range(11)]
    P += [H(rr(x, -19.8, x+4.4, -16.4, .5), 31.4, 32.15, 'paint', .15) for x in (1, 6.6)]+[bolt((22.6, -20.2, 31.6), Z, .5, .3), bolt((11, -32, 31.6), Z, .4, .3)]
    # the two sloping fields
    m = wing(P, (0, -14.1, 32), (25.5, -19.8, 32), (0, -5.66, 36), 0); q = [H(rr(1.2, .8, 25.6, 8.2, .5), -.3, .35, 'paint', .15)]+[H(rr(2+k*2.3, y, 3.9+k*2.3, y+1.9, .3), .3, .8, 'lamp' if (k*3+int(y)) % 7 == 0 else 'accent' if (k*5+int(y)) % 11 == 0 else 'dark', .12, 1) for k in range(10) for y in (1.5, 3.8, 6.0)]; P += moved(q, m)
    m = wing(P, (0, -5.66, 36), (31.1, -14.1, 36), (0, 2.83, 56), 0); fr = H([(.6, .8), (31.4, .8), (36.6, 20.6), (.6, 20.6)], -.4, .5, 'paint', 0); cut(fr, H(rr(3, 5, 17.8, 18.6, .6), .05, 2, 'dark', 0), H(rr(19.6, 9.6, 30.2, 18.6, .6), .05, 2, 'dark', 0)); q = [bevel(fr, .2, 3, 30)]
    q += [H(rr(3.7, 5.7, 17.1, 17.9, .4), -.2, .3, 'screen', .05, 1), H(rr(20.3, 10.3, 29.5, 17.9, .4), -.2, .3, 'screen', .05, 1)]+[H(rr(3+k*1.9, 1.7, 4.5+k*1.9, 3.9, .3), .4, .95, 'steel' if k % 3 else 'accent', .12, 1) for k in range(8)]
    q += [bevel(cyl('knob', (21+k*3.4, 6.6, .4), Z, 1.1, .9, 24, 'steel'), .18, 2) for k in range(4)]+[H(rr(20.8+k*3.4, 6.5, 21.0+k*3.4, 7.6, .05, 1), 1.2, 1.4, 'lamp', .02, 1) for k in range(4)]+[bevel(cyl('led', (20.4+k*1.6, 3.2, .4), Z, .4, .35, 12, 'lamp' if k % 2 else 'accent'), .08, 1) for k in range(8)]
    q += [H(rr(33.0, 11, 35.0, 18.6, .4), .4, .8, 'frame', .1)]+[bolt((x, y, .5), Z, .36, .1, 'steel', 'socket') for x, y in ((1.4, 1.6), (30.9, 1.8), (1.4, 19.8), (35.6, 19.8), (18.7, 11))]; P += moved(q, m)
    # hood over the screens, grab rails, top with fins
    P += [poly([(0, 1.0), (38, -8.8), (39.4, -5.4), (0, 4.6)], 55.6, 57.2, 'frame', .3)]+[poly([(2, 9+k*4.2), (34-k*4.2, 9+k*4.2), (32.6-k*4.2, 11+k*4.2), (2, 11+k*4.2)], 55.8, 56.6, 'dark', .15) for k in range(6)]
    sd = [F(rr(-12, 7, 12, 26, 1), .2, -.4, 'paint', .15), F([(-6, 34.4), (12.4, 34.4), (12.4, 53.6), (7, 53.6), (-4.6, 38)], .2, -.4, 'paint', .15)]+[F(rr(-9.6+k*3.2, 10, -8+k*3.2, 23, .7), -.3, -.6, 'dark', .08, 1) for k in range(7)]   # plain side towards the room
    sd += [bolt((x, -.4, z), OUT_, .5, .3) for x, z in ((-11, 8), (11, 8), (-11, 25), (11, 25), (-4, 35.4), (11.4, 35.4), (11.4, 52.4))]+[F(rr(.6, 38.6, 9.6, 46, .5), -.3, -.8, 'frame', .15), F(rr(3, 41.6, 7.4, 43.2, .6), -.7, -1.1, 'dark', .1)]
    P += moved(sd, Matrix.Translation((35.15, -9.75, 0)) @ Matrix.Rotation(math.radians(45), 4, 'Z'))
    return halfx(join('modconsole3', P))
def console_corner():
    """both halves, turned so that the back stands in a corner of the room"""
    o = console(); q = moved([link(bpy.data.objects.new('half', o.data.copy()))], Matrix.Scale(-1, 4, (1, 0, 0))); return join('modconsole3', moved([o, *q], Matrix.Rotation(math.radians(-45), 4, 'Z')))
CORNER = [('column', [(-32, 4), (4, -32), (32, -32), (32, 32), (-32, 32)], 0, 29), ('column', [(-32, -16), (-16, -32), (4, -32), (-32, 4)], 28, 32), ('column', [(-32, 4), (4, -32), (32, -32), (32, 32), (-32, 32)], 28.5, 33),
    ('column', [(-32, 14), (0, 0), (32, 32), (-32, 32)], 32, 45), ('column', [(0, 0), (14, -32), (32, -32), (32, 32)], 32, 45), ('column', [(-32, 20), (1, 1), (32, 32), (-32, 32)], 44, 56), ('column', [(1, 1), (20, -32), (32, -32), (32, 32)], 44, 56)]
