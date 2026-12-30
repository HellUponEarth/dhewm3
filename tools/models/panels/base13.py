# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the thirteenth batch: shutters with rods, bolted rails and flaps from the bases, two EnPro walls, Mars City's narrow
grille and hangar door. Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule, lean
from base6 import rivets
from base12 import regular
from walls import scale, tube

def pp(B, pts, top, mat='paint', t=.5, w=.3): return bevel(plate('plate', poly(*pts), B, top, mat, t), w)
def thin(P, a, s):
    """flattens a model to lie on top of its surface: some lamps are plates a hair's breadth off a ceiling, whose own panels
    would show through a deep window. a is the new height of the surface, s the scale of the depth"""
    m = Matrix.Translation((a, 0, 0)) @ Matrix.Diagonal((s, 1, 1, 1))
    for o in P: o.data.transform(m @ o.matrix_world); o.matrix_world.identity()   # the export reads the bare mesh
    return P
def mirror(pts, w): return [(w-x, y) for x, y in pts][::-1]

# ---- sunken rail with two rows of bolts between two sheets, a hand wheel across it, 128 x 64 (sopanel13)
def sopanel13():
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8)]
    for y0, y1, yk in ((-2, 47, 39), (79, 130, 88)):
        o = plate('sheet', R(1, y0, 255, y1), B, 0, 'paint', .6)
        for x in (25.6, 76.8, 128, 179.2, 230.4): hole(o, regular(x, yk, 10, 20), 1.7, 'frame', 0, 1.1)
        for x in (5, 12, 244, 251): [hole(o, R(x-1, y-3.4, x+1, y+3.4), .9, 'dark', 0, .15) for y in ((12, 35) if y0 < 0 else (90, 113))]
        for x in (51.2, 102.4, 153.6, 204.8): [hole(o, R(x-.9, y-2.4, x+.9, y+2.4), .9, 'dark', 0, .15) for y in ((10, 39) if y0 < 0 else (88, 117))]
        P.append(bevel(o, .3)); P += [cyl('lens', (-1.68, *p2(x, yk)), X, 4.1, .9, 18, 'frame', 3.2) for x in (25.6, 76.8, 128, 179.2, 230.4)]
        P += [slab(R(x-w, y, x+w, y+h, .3), -.4, .3, 'frame', .25, .15) for x in (51.2, 204.8) for y, w, h in (((14, 8, 5),) if y0 < 0 else ((107, 8, 5),))]
    P += [slab(R(-3, 51, 259, 76), B, -1.7, 'frame', .5, .3)]+[cyl('collar', (-1.5, *p2(x, y)), X, 2.7, 1.1, 14, 'frame', 2.1) for x, y in [(12.8+25.6*k, 58.4) for k in range(10)]+[(25.6*k, 69) for k in range(1, 10) if k not in (4, 5, 6)]]
    P += [cyl('bolt', (-.95, *p2(x, y)), X, 1.35, .8, 6, 'dark', 1.1) for x, y in [(12.8+25.6*k, 58.4) for k in range(10)]+[(25.6*k, 69) for k in range(1, 10) if k not in (4, 5, 6)]]
    o = plate('wheel', regular(128, 87.4, 31.4, 36), -1, .9, 'frame', .5); hole(o, regular(128, 87.4, 22.6, 32), 1.8, 'dark', .9, .4); P += [bevel(o, .25), slab(R(104, 76, 152, 82), -1, .7, 'frame', .35, .2), slab(R(120, 80, 136, 112), -1, .5, 'frame', .35, .2), cyl('hub', (.8, *p2(128, 87.4)), X, 4.2, .8, 20, 'frame', 3.4)]
    P += rivets([(x, y) for x in (25.6, 76.8, 179.2, 230.4) for y in (24.6, 104)], 0, .75, .4, 8, 'dark')+rivets([(128, 60), (128, 115)], .9, .7, .3, 8, 'dark')+[slab(R(16, 109, 31, 119.6), -.2, .2, 'frame', .1, .08)]; return done('sopanel13', P, 128, 64)

# ---- piston between two round guides over a stepped apron, 64 x 128 (enwall11)
def enwall11():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8)]
    o = plate('back', poly((.4, -2), (63.6, -2), (63.6, 55), (.4, 55)), B, -1.8, 'paint', .4); [hole(o, capsule(x, 5.4, 2.6, .8, math.pi/2), .9, 'dark', -1.8, .15) for x in (6.6, 57.4)]; P.append(o)
    P += [cyl('guide', (-1.9, *p2(32+s*11.4, 36)), X, 16.2, 2.6, 40, 'paint', 13.6) for s in (-1, 1)]+[cyl('ring', (.2, *p2(32+s*11.4, 36)), X, 6.4, .8, 20, 'frame', 5) for s in (-1, 1)]+[cyl('eye', (.75, *p2(32+s*11.4, 36)), X, 3.4, .8, 14, 'dark', 2.8) for s in (-1, 1)]
    a = [(8, 21), (8, 18.4), (11, 17.4), (23, 17.4), (23, 20.4), (17, 20.6), (11, 24), (8, 29)]; P += [pp(B, q, .9, 'frame', .3, .2) for q in (a[::-1], mirror(a[::-1], 64))]
    s = [(-1, 50), (9, 50), (19.6, 58), (19.6, 79), (10.6, 93), (10.6, 100), (-1, 100)][::-1]; P += [pp(B, q, .3, 'paint', 2.0, .4) for q in (s, mirror(s, 64))]
    t = [(2.6, 53), (12.6, 61), (12.6, 74), (5, 86), (2.6, 86)][::-1]; P += [pp(B, q, .8, 'paint', .4, .25) for q in (t, mirror(t, 64))]
    P += [pp(B, ((11, 101), (15, 97), (22, 92.6), (42, 92.6), (49, 97), (53, 101), (54.4, 112), (48, 124), (16, 124), (9.6, 112)), .2, 'paint', 1.2, .4)]
    P += [slab(R(20.6, 54, 43.4, 92), B, -2.4, 'frame', .4, .25), slab(R(23.4, 1.6, 40.6, 18, 1.6), B, .4, 'frame', .7, .35), pp(B, ((24.4, 14), (39.6, 14), (39.6, 73), (36.6, 76), (36.6, 84), (34.6, 86), (29.4, 86), (27.4, 84), (27.4, 76), (24.4, 73)), 1.6, 'paint', .8, .4)]
    P += [slab(R(20.6, y, 43.4, y+3, .3), B, -.9, 'frame', .3, .2) for y in (58, 64, 70)]+[slab(R(28.6, 46, 35.4, 57, .6), 1.4, 1.85, 'dark', .2, .1), slab(R(30.4, 43.4, 33.6, 48, .3), 1.4, 1.95, 'frame', .15, .1)]
    P += [slab(R(x, y, x+1.2, y+2.4), 1.4, 1.72, 'dark', .05, 0) for x in (28, 34.8) for y in (8, 22.6, 64)]+[slab(R(26, 120, 38, 122, .2), .1, .5, 'dark', .1, .08)]+[beam(a, b, 1.6, .1, .5, 'dark', .15) for a, b in (((19, 119), (23, 112)), ((45, 119), (41, 112)))]+[slab(R(x, 92, x+4.4, 93.4), .2, .6, 'dark', .08, 0) for x in (16, 43.6)]
    P += [slab(R(-1, 125, 65, 131), B, -.8, 'frame', .4, .25)]+[slab(R(x, y, x+1, y+5), .2, .6, 'dark', .05, 0) for x in (3.4, 59.6) for y in (88, 94)]+rivets([(x, y) for x in (9, 55) for y in (60.4, 73.4)]+[(14, 114), (50, 114)], .5, .8, .3, 6, 'frame'); return done('enwall11', P, 64, 128)

# ---- three rods each side of a post in a deep window, 128 x 64 (mcityc29)
def mcityc29():
    scale(2, 64); B = -5; P = [ground(256, 128, 4.8)]; o = plate('rim', R(.6, .6, 255.4, 127.4, 2.4), B, 0, 'paint', .9); hole(o, R(14, 14, 242, 112.6, 8), 4.6, 'rubber', 0, 1.4)
    [hole(o, R(x, 8.4, x+9, 10), .8, 'dark', 0, .1) for x in (68, 179)]; P.append(bevel(o, .35)); P += [slab(R(x, y, x+22, y+h), B, -.9 if y > 60 else -1.2, 'frame', .3, .2) for x in (40, 192) for y, h in ((12, 6), (108, 6))]
    P += [slab(R(17, 38, 239, 48), -4.8, -3.6, 'frame', .5, .3), slab(R(17, 66, 239, 82), -4.8, -3.6, 'frame', .5, .3)]
    for a, b in ((21, 121), (133, 235)):   # brackets at both ends, a sleeve and a rod in each row
        P += [pp(-4.8, ((a, 20), (a+11, 20), (a+11, 25), (a+7, 29), (a+7, 98), (a+11, 102), (a+11, 107), (a+4, 107), (a, 103)), -.5, 'frame', .5, .3), pp(-4.8, ((b-11, 20), (b, 20), (b, 103), (b-4, 107), (b-11, 107), (b-11, 102), (b-7, 98), (b-7, 29), (b-11, 25)), -.5, 'frame', .5, .3)]
        for y in (32, 62.6, 93): P += [cyl('rod', (-1.8, *p2(a+10, y)), Y, 1.5, (b-a-20)/2, 12, 'lamp')]+[cyl('sleeve', (-1.8, *p2(x, y)), Y, 2.4, 3.8, 12, 'frame', 2.4) for x in (a+8, b-15.6)]+[slab(R(x-3.6, y-7, x+3.6, y+9, .4), -4.8, -2.6, 'frame', .4, .25) for x in (a+12, b-12)]
        P += [slab(R(a+(66 if a < 60 else 9), y, a+(90 if a < 60 else 33), y+4.4), -3.7, -3.3, 'dark', .1, 0) for y in (47, 74)]
    P += [slab(R(90, 116, 166, 122.6, 1), -.2, .35, 'frame', .4, .22)]+rivets([(11, 11), (245, 11), (11, 116.6), (245, 116.6)], 0, 1.1, .5, 10, 'frame')+rivets([(x, y) for x in (9.6, 246.4) for y in (24, 103)], 0, .55, .3, 6, 'dark'); return done('mcityc29', thin(P, 3.0, .36), 128, 64)

def lfwall18a():   # two long boards in a frame, a sloped band between them, 128 x 32
    scale(4, 32); B = -2.6; P = [ground(512, 128, 2.4), slab(R(-3, -3, 15, 131), B, .1, 'frame', .35, .22), slab(R(497, -3, 515, 131), B, .1, 'frame', .35, .22), slab(R(17, 107, 495, 131), B, -.1, 'frame', .35, .22)]
    for y0, y1, h in ((-3, 39, (14, 37)), (65, 103, (72, 95))):
        o = plate('board', R(33, y0, 479, y1), B, -.2, 'paint', .3); hole(o, R(253, h[0], 259, h[1]), .8, 'dark', -.2, .1); P.append(bevel(o, .22))
    P += [fold(21, 491, [(39.6, -.3), (43, .1), (61, .1), (64.4, -.3)], 'paint', B)]+rivets([(x, y) for x in (118, 186, 330) for y in (11,)]+[(x, 82) for x in (150, 402)], -.2, 0.75, .3, 8, 'frame')+rivets([(x, 52) for x in (60, 224, 288, 452)], .1, 0.75, .3, 8, 'frame'); return done('lfwall18a', P, 128, 32)

# ---- rusty sheet over a small radiator, 64 x 128 (a_r2panel2)
def r2panel2b():
    scale(1, 128); B = -4; P = [ground(64, 128, 3.8), slab(R(1.8, 1.6, 62.2, 93.4), B, 0, 'paint', .8, .35)]+[beam(a, b, .8, -.1, .2, 'frame', .1) for a, b in (((5, 5.4), (7, 7.4)), ((59, 5.4), (57, 7.4)), ((5, 91), (7, 89)), ((59, 91), (57, 89)))]
    o = plate('foot', poly((1.6, 95), (62.4, 95), (62.4, 98), (60.6, 100), (60.6, 110), (62.4, 112), (62.4, 121), (54, 121), (54, 127.6), (10, 127.6), (10, 121), (1.6, 121), (1.6, 112), (3.4, 110), (3.4, 100), (1.6, 98)), B, -.4, 'paint', .4); hole(o, R(7.4, 97, 56.6, 113.6, 5), 2.6, 'rubber', -.4, 1.3); P.append(bevel(o, .3))
    P += [slab(R(12.2+2.36*k, 99.4, 13.6+2.36*k, 111.2), -3.2, -1.0, 'frame', .25, .15) for k in range(18)]+[slab(R(10.4, y, 54, y+1.2), -3.2, -.7, 'frame', .2, .15) for y in (98.6, 110.8)]
    P += [slab(R(x, 95.4, x+w, 97.4, .2), -.6, .2, 'frame', .2, .15) for x, w in ((26, 5), (33, 5), (18, 3), (43, 3))]+[slab(R(x, 102, x+2.2, 107.4, .2), -.6, .1, 'frame', .2, .15) for x in (4.6, 57.2)]+[slab(R(22.4, 115.2, 41.6, 121.4, .4), -.6, .4, 'frame', .35, .2), slab(R(24, 118, 40, 119.4), .3, .6, 'dark', .08, 0), slab(R(2, 122.6, 9.4, 127.6), B, 0, 'frame', .35, .22), slab(R(54.6, 122.6, 62, 127.6), B, 0, 'frame', .35, .22)]
    P += rivets([(x, y) for x in (6, 58) for y in (30, 62)], 0, .8, .3, 8, 'frame'); return done('r2panel2b', P, 64, 128)

def gotbflat1():   # tall sheet over a low one, eight bolts, 64 x 128
    scale(1, 128); P = [ground(64, 128, 2.6), slab(R(.7, .7, 63.3, 95.2), -2.8, 0, 'paint', .35, .25), slab(R(.7, 96.6, 63.3, 127.3), -2.8, 0, 'paint', .35, .25)]
    P += [cyl('washer', (.1, *p2(x, y)), X, 1.7, .24, 12, 'frame', 1.5) for x in (6, 57.6) for y in (5.4, 90, 100.6, 123.6)]+rivets([(x, y) for x in (6, 57.6) for y in (5.4, 90, 100.6, 123.6)], .2, 1.0, .4, 6, 'steel'); return done('gotbflat1', P, 64, 128)

# ---- pale panel with a lid, a step and a louvre between dark combs, 64 x 128 (stepanel6)
def stepanel6():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8)]
    for y0, y1, a, b in ((-1, 62.4, 15.6, 200), (63.6, 129, 78, 103)):
        L = [(20.6, y0), (20.6, y1), (4.6 if y0 > 0 else 6, y1)]+([(6, 15.6), (4.6, 13.4), (4.6, y0)] if y0 < 0 else [(4.6, 78.4), (6, 80.4), (6, 101.6), (4.6, 104), (4.6, y1)][::-1]+[(4.6, y0)])
        if y0 > 0: L = [(20.6, y0), (20.6, y1), (4.6, y1), (4.6, 104), (6, 101.6), (6, 80.4), (4.6, 78.4), (4.6, y0)]
        P += [pp(B, q, 0, 'paint', .4, .28) for q in (L, mirror(L, 64))]
    P += [slab(R(22, 4, 42, 41.4), B, .8, 'paint', .9, .4), slab(R(25.6, 11.4, 38.4, 14.4, .3), .6, 1.0, 'dark', .1, .08), slab(R(21.4, 42.6, 42.6, 49.8), B, -1.2, 'frame', .4, .25), slab(R(21.4, 50.6, 42.6, 55.6), B, -.2, 'paint', .3, .2), slab(R(27.6, 52.2, 36.4, 54.2, .2), -.4, .1, 'dark', .1, 0)]
    P += [lean(21.4, 56.4, 42.6, 64.4, .2, -1.6, 'paint', B), slab(R(21.6, 65.4, 42.4, 89.6, 1), B, .9, 'frame', .9, .4)]; o = plate('louvre', R(21.4, 91.4, 42.6, 129), B, -.2, 'frame', .4); hole(o, R(24.4, 95, 39.6, 122.6), 2.0, 'rubber', -.2, .4); P.append(bevel(o, .28))
    P += [lean(25.6, 96+3.2*k, 38.4, 98.8+3.2*k, -1.9, -.35, 'frame', -2.4) for k in range(8)]+[slab(R(x, 70.4, x+2.4, 86, .3), -.2, .6, 'frame', .25, .15) for x in (17.4, 44.2)]
    for x0, x1 in ((-1, 3.4), (60.6, 65)):
        for y in (0, 64): P += [slab(R(x0, y+a, x1, y+b), B, d, 'frame', .3, .2) for a, b, d in ((-1, 14, -1.2), (15, 23, -.5), (24, 37.4, -1.4), (38.4, 45, -.8), (46, 53.4, -.2), (54.4, 62, -1.2))]+[slab(R(max(x0, .3), y+27, min(x1, 63.7), y+34, .2), -1.6, -1.0, 'dark', .1, 0)]
    P += rivets([(x, y) for x in (10, 54) for y in (6, 58.4, 69.6, 122.4)], 0, 1.05, .35, 8, 'frame')+[slab(R(x, y, x+2.6, y+3, .2), -.1, .4, 'frame', .15, .1) for x in (17.4, 44) for y in (4.4, 53)]; return done('stepanel6', P, 64, 128)

# ---- flap to lift out, six sided plates in its lower corners, 128 x 64 (lfwall31b)
def lfwall31b():
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8), fold(-3, 259, [(-2, -2), (6, -.5), (27.6, 0), (29, -.4)], 'paint', B)]
    o = plate('flap', poly((1, 31), (255, 31), (255, 68), (228, 68), (222, 81), (208, 82), (201, 95), (201, 129), (55, 129), (55, 95), (48, 82), (34, 81), (28, 68), (1, 68)), B, 0, 'paint', .9); hole(o, R(110, 36.6, 146, 48.6, 1), 1.9, 'dark', 0, .4); P.append(bevel(o, .32))
    P += [slab(R(114, 41.4, 142, 45.4, .4), -1.9, .5, 'steel', .4, .2)]+[slab(R(x, 33, x+4, 35, .2), -.1, .4, 'frame', .1, 0) for x in (110, 142)]+[slab(R(x, 49.6, x+4, 51.6, .2), -.1, .4, 'frame', .1, 0) for x in (110, 142)]+[fold(57, 199, [(84, 0), (87, .45), (115, .45), (118.6, -.3)], 'paint', -1)]
    for s in (0, 1):
        f = lambda x: 256-x if s else x
        P += [cyl('six', (-1.7, *p2(f(x), y)), X, 6.3, 2.6, 6, 'frame', 5.0) for x, y in ((16, 83.6), (38, 97), (16, 110.6))]+[cyl('lid', (.55, *p2(f(x), y)), X, 3.9, .5, 6, 'frame', 3.4) for x, y in ((16, 83.6), (38, 97), (16, 110.6))]
        P += [slab(R(min(f(30), f(54)), 113, max(f(30), f(54)), 131), B, -1.4, 'frame', .4, .25)]+[cyl('knob', (-1.1, *p2(f(x), 121.4)), X, 1.8, 1.0, 10, 'frame', 1.4) for x in (36, 46)]+[slab(R(min(f(11), f(22)), 63, max(f(11), f(22)), 64.6), -.1, .35, 'dark', .08, 0), slab(R(min(f(5), f(31)), 34, max(f(5), f(31)), 46.4), -.2, .22, 'frame', .1, .08)]
        P += [slab(R(f(x)-1.2, 11, f(x)+1.2, 24, .3), -.6, .35, 'dark', .1, .08) for x in (6, 19, 32)]+rivets([(f(x), y) for x, y in ((54, 77.4), (59.6, 87), (65, 96.4))], 0, 1.5, .5, 10, 'frame')
    return done('lfwall31b', P, 128, 64)

# ---- hangar door leaf with two sheets, posts at the sides, 128 x 128 (mchangar15)
def mchangar15():
    scale(1, 128); B = -4; P = [ground(128, 128, 3.8)]; o = plate('leaf', R(13.6, 1.6, 114.4, 126.4), B, 0, 'paint', .8); [hole(o, R(24, y0, 104, y1), .55, 'frame', 0, .2) for y0, y1 in ((16, 56.6), (71, 112))]; [hole(o, R(56, y, 72, y+4.6, .4), .9, 'dark', 0, .3) for y in (4.6, 118.4)]; P.append(bevel(o, .32))
    P += [slab(R(25, y0, 103, y1), -.7, .25, 'paint', .35, .22) for y0, y1 in ((17, 55.6), (72, 111))]+[slab(R(x, y, x+11, y+1.2), .1, .5, 'frame', .08, 0) for x in (27, 58.5, 90) for y in (13.4, 58, 68.4, 113.4)]+[slab(R(x, y, x+5.6, y+2.4, .2), -.1, .4, 'frame', .15, .1) for x in (16.4, 106) for y in (4.6, 62, 119.6)]
    P += [slab(R(x0, -2, x1, 130), B, d, 'paint', .4, .28) for x0, x1, d in ((8.6, 12.2, -1.8), (115.8, 119.4, -1.8), (6, 8, -.7), (120, 122, -.7))]+[slab(R(x0, y0, x1, y1), B, .3, 'paint', .5, .3) for x0, x1 in ((-2, 5.2), (122.8, 130)) for y0, y1 in ((-2, 10), (16, 111), (117.6, 130))]+[slab(R(x, 57.6, x+2, 69), .2, .6, 'dark', .1, 0) for x in (1.8, 124.2)]
    P += rivets([(x, y) for x in (20, 108) for y in (22, 49, 78, 105)], 0, .75, .3, 6, 'frame'); return done('mchangar15', P, 128, 128)

# ---- ribbed hood, four plates around it and a sill, 128 x 128 (enwall6)
def enwall6():
    scale(1, 128); B = -5; P = [ground(128, 128, 4.8)]; o = plate('sill', R(.6, 105.4, 127.4, 127.4), B, 0, 'paint', .4); hole(o, R(58, 110.8, 70, 113.6, .3), .9, 'dark', 0, .2); P.append(bevel(o, .3))
    u = [(-1, -1), (37, -1), (37, 26), (20.6, 42.4), (-1, 42.4)][::-1]; l = [(-1, 45), (21, 45), (32.4, 58.4), (22.6, 103.4), (-1, 103.4)][::-1]; c = [(23, 43.6), (38.4, 28.4), (41.6, 33), (34, 57.2)][::-1]
    for q, t, d in ((u, 1.1, 0), (l, 1.1, 0), (c, .7, .4)): P += [pp(B, a, d, 'paint', t, .35) for a in (q, mirror(q, 128))]
    P += [slab(R(38.8, -1, 89.2, 17.4), B, -.3, 'paint', .4, .28), pp(B, ((38.8, 19), (89.2, 19), (89.2, 26), (85, 31.6), (43, 31.6), (38.8, 26)), 0, 'paint', .7, .32)]+[slab(R(x, 3.6, x+8.4, 13.6, .5), -.5, .3, 'frame', .4, .22) for x in (40.8, 78.8)]
    e = lambda y: 43.4-(y-34)*.262   # left edge of the opening, it widens downwards
    f = [(e(104)-2.6, 104.4), (e(37)-2.6, 37), (43, 33.4), (85, 33.4), (128-e(37)+2.6, 37), (128-e(104)+2.6, 104.4), (128-e(104)-1.4, 104.4), (128-e(39)-1.4, 39.6), (82.6, 37.2), (45.4, 37.2), (e(39)+1.4, 39.6), (e(104)+1.4, 104.4)]; P.append(pp(B, f, .5, 'frame', .5, .3))
    for k in range(17):
        y = 39.6+3.86*k; P.append(pp(B, ((e(y)+1, y), (127-e(y), y), (127-e(y+2.5), y+2.5), (e(y+2.5)+1, y+2.5)), -.9, 'frame', .7, .3))
    P += [beam(a, b, 1.3, -.2, .35, 'dark', .1) for a, b in (((25, 21), (30, 26)), ((103, 21), (98, 26)), ((45, 26.4), (47, 29.4)), ((83, 26.4), (81, 29.4)))]+[slab(R(x, y, x+7, y+3, .3), -.1, .4, 'dark', .1, .08) for x in (3, 118) for y in (6.6, 95)]
    P += rivets([(x, y) for x, y in ((30, 6.6), (98, 6.6), (29, 45.6), (99, 45.6), (20, 53.4), (108, 53.4), (27, 62), (101, 62), (8, 111.6), (120, 111.6), (8, 122.6), (120, 122.6))], 0, 1.1, .4, 8, 'frame'); return done('enwall6', P, 128, 128)

def minwall1():   # square sheet on four deep bolts, 64 x 64
    scale(2, 64); o = plate('sheet', R(1.4, 1.4, 126.6, 126.6, 1.2), -2.8, 0, 'paint', .5); [hole(o, regular(x, y, 4.6, 14), 1.1, 'frame', 0, .7) for x in (24, 102) for y in (18.6, 110.4)]
    return done('minwall1', [ground(128, 128, 2.6), bevel(o, .3)]+rivets([(x, y) for x in (24, 102) for y in (18.6, 110.4)], -1.1, 1.5, 1.0, 6, 'steel'), 64, 64)

# ---- narrow plate with a tall grille and a small one, 32 x 128 (mcityc6_2)
def mcityc6_2():
    scale(1, 128); B = -3.6; P = [ground(32, 128, 3.4)]; o = plate('upper', R(5.2, -1, 26.8, 79.4), B, 0, 'paint', .35); hole(o, R(7, 8, 25, 76.4, .4), 2.4, 'rubber', 0, .4); P.append(bevel(o, .25)); P += [lean(6.8, 8.6+4.0*k, 25.2, 11.2+4.0*k, -1.5, -.1, 'frame', -2.8) for k in range(17)]
    o = plate('lower', R(5.2, 80.6, 26.8, 119), B, -.1, 'paint', .35); hole(o, R(7.4, 107.6, 24.6, 116.6, .3), 1.8, 'rubber', -.1, .3); P.append(bevel(o, .25)); P += [lean(7.4, 108.2+2.2*k, 24.6, 109.6+2.2*k, -1.3, -.2, 'frame', -2.2) for k in range(4)]+[slab(R(10.4, 82.6, 21.6, 96.4, .3), -.2, .2, 'frame', .1, .08)]
    P += [slab(R(x0, y0, x1, y1), B, -.5, 'paint', .3, .22) for x0, x1 in ((-1, 4.4), (27.6, 33)) for y0, y1 in ((-1, 47.6), (48.4, 79.4), (80.6, 119))]+[slab(R(-1, 120, 33, 129), B, -.7, 'frame', .35, .22), slab(R(-1, 121.4, 6, 129, .3), B, .2, 'frame', .35, .22), slab(R(26, 121.4, 33, 129, .3), B, .2, 'frame', .35, .22)]
    P += rivets([(x, y) for x in (6.6, 25.4) for y in (3, 6, 98.6)]+[(6.8, 82.6), (25.2, 82.6), (16, 124.6)], -.05, .55, .28, 6, 'frame'); return done('mcityc6_2', P, 32, 128)

# ---- long plate with a bright lid, a knob and a ragged corner, 128 x 32 (sopanel10a)
def sopanel10a():
    scale(4, 32); B = -3; P = [ground(512, 128, 2.8)]; o = plate('main', poly((52, 3), (445, 3), (445, 125), (123, 125), (123, 111), (77, 111), (70, 105), (52, 105)), B, 0, 'paint', .8); hole(o, R(340, 18, 430, 48, 8), 1.0, 'dark', 0, .4); hole(o, regular(403, 85, 17, 24), 1.4, 'frame', 0, 1.6); hole(o, R(347, 84, 369, 88), .7, 'dark', 0, .1)
    [hole(o, R(x, 106.6, x+36, 111.4), .7, 'dark', 0, .1) for x in (129, 169, 209)]; P += [bevel(o, .3), slab(R(343.4, 21.4, 426.6, 44.6, 6), -1.2, .45, 'steel', .8, .3), cyl('knob', (-.9, *p2(403, 85)), X, 3.0, 1.6, 20, 'dark', 2.5), slab(R(61, 12, 155, 83), -.2, .3, 'paint', .4, .2), slab(R(78, 103, 111, 109), -.1, .3, 'dark', .1, .08)]
    P += [slab(R(-4, 5, 22, 124), B, -.2, 'paint', .4, .25), slab(R(35, 3, 45, 125), B, -.6, 'frame', .35, .22), slab(R(24, 10, 33, 36), B, -.9, 'frame', .25, .15), slab(R(24, 86, 33, 112), B, -.9, 'frame', .25, .15), slab(R(54, 114, 120, 131), B, -1.6, 'frame', .35, .2), slab(R(451, 5, 516, 124), B, -.2, 'paint', .4, .25)]
    P += [slab(R(x, y, x+9, y+24), -.4, .3, 'dark', .12, .08) for x in (496,) for y in (12, 87)]+rivets([(462, 22), (462, 97), (351, 33), (419, 33)], -.2, .8, .5, 8, 'frame')+[slab(R(x, 0, x+10, 9), -.4, .35, 'frame', .2, .12) for x in (139, 379)]; return done('sopanel10a', P, 128, 32)

# ---- striped rail over a studded plate with clamps below, 128 x 64 (sopanel9)
def sopanel9():
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8), fold(-3, 259, [(-1, -1.4), (3, .2), (9, .5), (12, .2)], 'frame', B), fold(-3, 259, [(13, -2), (17, -1.2), (31, -.9), (40, -1.5), (44.6, -2.4)], 'paint', B)]
    o = plate('plate', R(-3, 46.4, 259, 119), B, 0, 'paint', .9)
    for x in (4, 132): hole(o, R(x, 80, x+120, 105.6, 5), .8, 'paint', 0, 1.4)
    [hole(o, R(x-1.1, 71, x+1.1, 78, .3), .8, 'dark', 0, .15) for x in (0.0001, 64, 128, 192, 256)[1:4]]; P.append(bevel(o, .32))
    P += rivets([(x+a, y) for a in (0, 128) for x, y in [(24+19.6*k, 88) for k in range(5)]+[(14.4+19.6*k, 97.6) for k in range(6)]], -.8, 1.25, .9, 10, 'frame')+rivets([(x, y) for x in (0, 128, 256) for y in (52, 107)], 0, 1.0, .5, 8, 'frame')
    P += [cyl('six', (.3, *p2(224, 66.6)), X, 4.0, .9, 6, 'frame', 3.3), cyl('six', (.6, *p2(224, 66.6)), X, 2.0, .9, 6, 'dark', 1.6)]+[slab(R(x, 49.8, x+12.6, 54.4, .2), -.1, .25, 'frame', .1, .08) for x in (4, 20, 36)]+[slab(R(171, 49.8, 210, 54.4, .2), -.1, .35, 'accent', .1, .08)]
    P += [slab(R(-3, 120.6, 259, 131), B, -2, 'frame', .4, .25)]+[slab(R(x-10, 116.6, x+10, 131, 1), B, .7, 'frame', .5, .3) for x in (0, 128, 256)]+rivets([(128, 124.6)], .7, 1.4, .5, 6); return done('sopanel9', P, 128, 64)

# ---- shield with a groove over a striped beam, pipes and louvres at its sides, 128 x 128 (sopanel25)
def sopanel25():
    scale(1, 128); B = -6; P = [ground(128, 128, 5.8)]; two = lambda q, *a: [pp(B, p, *a) for p in (q, mirror(q, 128))]
    o = plate('shield', poly((38, 37.4), (90, 37.4), (90, 57), (92, 60), (90, 63), (90, 91), (77.6, 103.4), (50.4, 103.4), (38, 91), (38, 63), (36, 60), (38, 57)), B, 0, 'paint', 1.1); hole(o, poly((57, 38.6), (71, 38.6), (71, 71), (66.6, 75.4), (61.4, 75.4), (57, 71)), 2.6, 'rubber', 0, 1.0); [hole(o, regular(x, 81.6, 2.1, 12), 1.0, 'dark', 0, .3) for x in (54.6, 73.4)]; P += [bevel(o, .35), slab(R(60, 38, 68, 71.6, .8), -2.8, -.3, 'frame', .7, .35)]
    P += two(((-1, -1), (26, -1), (26, 34.6), (-1, 34.6)), -.9, 'frame', .4, .25)+two(((27.4, -1), (50, -1), (50, 20), (52, 23), (52, 34.6), (27.4, 34.6)), -.9, 'frame', .4, .25)
    P += [pp(B, ((56, 5), (72, 5), (72, 14), (75, 17), (75, 32), (68, 36), (60, 36), (53, 32), (53, 17), (56, 14)), .3, 'paint', .9, .35), slab(R(58, -1, 70, 4.4), B, -.6, 'frame', .4, .25), slab(R(61, 7, 67, 30, .4), .1, .7, 'frame', .4, .22)]
    P += two(((-1, 38), (33, 38), (33, 55), (29, 59), (24, 64), (20, 64), (15, 58), (-1, 58)), 0, 'paint', .5, .3)+[slab(R(x, 38, x+2.4, 100), B, -2, 'frame', .3, .2) for x in (34.2, 91.4)]
    P += [cyl('pipe', (-2, *p2(x, 62)), Y, 2.6, 21, 12, 'frame') for x in (-1, 108)]+[cyl('sleeve', (-2, *p2(x, 62)), Y, 3.3, 2.4, 12, 'frame') for x in (2, 14.6, 111, 123.6)]+[cyl('ring', (.1, *p2(x, 42.6)), X, 2.8, .7, 12, 'frame', 2.2) for x in (14, 114)]+[slab(R(x, 37, x+2, 42), 0, .8, 'dark', .1, 0) for x in (13, 113)]
    P += two(((-1, 67.4), (13, 67.4), (13, 107.6), (-1, 107.6)), -1.0, 'frame', .4, .25)+two(((14.6, 67.4), (33, 67.4), (33, 88), (37, 94), (45, 102), (45, 104), (14.6, 104)), -.9, 'frame', .5, .28)+two(((19, 95.6), (23, 92), (32, 92), (38, 98), (33.6, 102), (19, 102)), .3, 'paint', .4, .25)
    P += [slab(R(15, 106.4, 113, 117.6), B, .2, 'paint', .5, .3), slab(R(9, 119, 119, 131), B, -1.2, 'frame', .4, .25)]+[slab(R(x, y, x+9.6, y+h, .5), B, d, 'paint', .4, .25) for x in (-1, 119.4) for y, h, d in ((111, 6.6, .2), (119, 10, -.2))]
    P += [slab(R(x0+4.6*k+2.3*(j % 2), y+2*j, x0+4.6*k+2.3*(j % 2)+2.8, y+2*j+.9), top-.2, top+.12, 'rubber', 0, 0) for x0, y, top, m in ((32, 28, -.9, 3), (81.6, 28, -.9, 3), (13, 121, -1.2, 6), (87.4, 121, -1.2, 6)) for j in range(3) for k in range(m)]
    P += [slab(R(x, y, x+2.4, y+1.2, .1), -.1, .35, 'dark', .1, 0) for x in (40.6, 85) for y in (78.4, 85)]+rivets([(x, y) for x, y in ((46, 41), (50.6, 43), (52, 47), (50.6, 60.6))]+[(128-x, y) for x, y in ((46, 41), (50.6, 43), (52, 47), (50.6, 60.6))], 0, .9, .35, 8, 'dark')+rivets([(x, y) for x in (3, 23.6, 104.4, 125) for y in (9.6, 32)], -.9, .8, .35, 6, 'frame')+[slab(R(x, y, x+1, y+4.6), -1.1, -.6, 'dark', .05, 0) for x in (11, 116) for y in (75, 101)]; return done('sopanel25', P, 128, 128)
