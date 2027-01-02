# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the twentieth batch: two EnPro walls, bundles of cables, a computer room cover, a control panel, a pressed rusty plate,
the plastic crates and the server cabinets. Drawn like base9.py, x to the right and y down."""
import math
import cables
from base import *
from base5 import fold, capsule
from base6 import rivets
from base13 import pp, mirror
from base18 import pair
from walls import scale, tube

UP = math.pi/2
def oval(x, y, l, r, a=0, n=7):
    """like capsule() with rounder ends, for the large ones"""
    c, s = math.cos(a), math.sin(a); q = [(l/2+r*math.cos(t), r*math.sin(t)) for t in (-UP+math.pi*k/n for k in range(n+1))]; q += [(-u, -v) for u, v in q]
    return [p2(x+u*c-v*s, y+u*s+v*c) for u, v in q][::-1]
def plates(P, pts, w, x, mat='paint', t=.5, b=.3, back=-6):   # a plate and its mirror image on a wall w wide
    P += [pp(back, pts, x, mat, t, b), pp(back, mirror(pts, w), x, mat, t, b)]

# ---- pale grille in a T-shaped frame under a hull plate, 128 x 128 (enwall1)
def enwall1():
    scale(1, 128); B = -7; w = 128; P = [ground(128, 128, 5.6)]
    o = plate('hull', poly((36.4, -3), (91.6, -3), (92, 1), (101, 13.6), (95.4, 25.4), (81.6, 25.4), (79.4, 22.8), (48.6, 22.8), (46.4, 25.4), (32.6, 25.4), (27, 13.6), (36, 1)), B, .4, 'paint', 1.1)
    [hole(o, capsule(x, y, 2, .9, UP), 1, 'rubber', .4, .2) for x in (35.6, 92.4) for y in (5.4, 21.6)]; P += [bevel(o, .35)]+[plate('mark', poly(*q), .3, .75, 'dark', .1) for q in (((31.6, 10), (31.6, 17.6), (29.2, 13.8)), ((96.4, 10), (98.8, 13.8), (96.4, 17.6)))]
    for q, s in ((((-3, -3), (26.4, -3), (26.4, 2), (21.6, 13.6), (3.4, 13.6), (3.4, 14.4), (-3, 14.4)), (18.4, 11)), (((3.4, 17.6), (22.4, 17.6), (25.2, 19), (30.4, 26.4), (36.8, 27.6), (37.8, 29), (37.8, 42), (36.6, 43.4), (4.6, 43.4), (3.4, 42)), (18.4, 19.8))):
        for f in (0, 1):
            pts = mirror(q, w) if f else q; o = plate('hull', poly(*pts), B, 0, 'paint', .9); m = lambda x: w-x if f else x; hole(o, capsule(m(s[0]), s[1], 1.8, .9, UP), 1, 'rubber', 0, .2)
            if s[1] > 15: [hole(o, capsule(m(x), 38.6, 1.6, .9, UP), 1, 'rubber', 0, .2) for x in (11, 26)]
            P.append(bevel(o, .32))
    # body with the opening, its lining, the grille
    o = plate('body', R(3.4, 45, 124.6, 98.6), B, -.2, 'paint', .8); hole(o, poly((17.4, 44), (110.6, 44), (108.4, 51), (108.4, 87.4), (104.4, 88.6), (102, 94.4), (26, 94.4), (23.6, 88.6), (19.6, 87.4), (19.6, 51)), 4.6, 'dark', -.2, .8); [hole(o, R(*q), .6, 'dark', -.2, .1) for q in pair(w, 13, 53.6, 15, 54.8)+pair(w, 13, 82.6, 15, 83.8)]; P.append(bevel(o, .32))
    o = plate('lining', poly((41, 25), (87, 25), (87, 46.4), (105.4, 46.4), (105.4, 85.6), (101, 92), (27, 92), (22.6, 85.6), (22.6, 46.4), (41, 46.4)), B, -2, 'frame', .8); hole(o, poly((45.6, 32.4), (82.4, 32.4), (82.4, 49), (103.4, 49), (103.4, 83.8), (82.4, 83.8), (82.4, 90), (45.6, 90), (45.6, 83.8), (24.6, 83.8), (24.6, 49), (45.6, 49)), 2.4, 'rubber', -2, .4); P.append(bevel(o, .4))
    P += [tube([(17, 47.2), (38.4, 47.2), (41.4, 44), (41.4, 29.6), (44.6, 27.4), (83.4, 27.4), (86.6, 29.6), (86.6, 44), (89.6, 47.2), (111, 47.2)], 1.7, -1.6, 'frame', 8, 3, 3)]+[slab(R(*q), -4, .3, 'steel', .3, .2) for q in pair(w, 23, 44.6, 26, 49.6)+pair(w, 30, 44.6, 33, 49.6)]+[slab(R(47, 26, 81, 30), B, -.3, 'paint', .4, .25)]
    for j in range(15):
        y = 35.2+3.75*j; a = range(4, 10) if y < 50 or y > 84 else range(13); P += [slab(R(25.8+6.15*k-.1, y, 25.8+6.15*k+3.8, y+1.5), -4.6, -3, 'accent', .35, .1) for k in a]
    P += [slab(R(*q), -3, -1.5, 'frame', .4, .25) for q in pair(w, 26, 85, 44.4, 91)]+[slab(R(*q), -2.2, -1.4, 'steel', .2, .12) for q in pair(w, 35.6, 87.4, 42, 88.4)]
    # sill, tube with its clamps, foot
    P += [fold(3.4, 124.6, [(99.2, -1), (100.4, 0), (103.4, 0), (107.4, .7), (112.6, .7), (113.8, -1)], 'paint', B), slab(R(44.8, 107.8, 82.4, 112), .5, 1, 'paint', .25, .15)]+[slab(R(*q), 0, .5, 'paint', .2, .12) for q in pair(w, 4.4, 99.8, 23, 102.6)]
    P += [tube([(-6, 118), (134, 118)], 3.7, -3.6, 'frame', 12)]+[slab(R(*q), B, .4, 'steel', .4, .28) for q in pair(w, 7.4, 113.8, 12.6, 122.4)]+[fold(-3, 131, [(122.4, -3), (123.6, -1), (127, 0), (131, .4)], 'paint', B)]+[slab(R(*q), B, -.8, 'frame', .3, .2) for q in pair(w, -3, -3, 2.6, 98.6)]
    return done('enwall1', P, 128, 128, back=-9)

# ---- long oval hatch with two lamps, 64 x 128 (enwall10)
def enwall10():
    scale(1, 128); B = -7; w = 64; P = [ground(64, 128, 5.6)]; o = plate('case', R(3, -3, 61, 111.4), B, 0, 'paint', .4); hole(o, oval(32, 66, 38, 23.4, UP), 3, 'dark', 0, .6); [hole(o, R(*q), .7, 'dark', 0, .1) for q in pair(w, 7.6, 4.6, 8.6, 6.2)+pair(w, 12, 19.6, 13, 21.4)+pair(w, 5, 27, 6, 28.4)+pair(w, 11.4, 109, 13, 110)]
    P += [bevel(o, .3)]+[slab(R(*q), B, -.5, 'frame', .35, .22) for q in pair(w, -3, -3, 2.4, 111.4)]; plates(P, [(4, 2.6), (19.6, 2.6), (19.6, 8), (13, 15.8), (4, 15.8)], w, .6, 'paint', .3, .2, -.2)
    P += [slab(poly(*q), .5, 1, 'rubber', .1, 0) for q in (capsule_pts(12, 9.6, 2.4, 1.6, .6), capsule_pts(52, 9.6, 2.4, 1.6, -.6))]+[slab(R(24.4, 3, 39.6, 12), -.1, .5, 'paint', .4, .25), pp(-.2, ((28, 12.6), (36, 12.6), (34.4, 15.2), (32.8, 16), (32.8, 24), (31.2, 24), (31.2, 16), (29.6, 15.2)), .5, 'paint', .15, .1)]+[slab(R(*q), -.2, .7, 'frame', .3, .2) for q in pair(w, 9, 21.6, 10.8, 42.4)+pair(w, 4, 30, 6.4, 104)]
    # the pale ring and what lies in it
    o = plate('ring', oval(32, 66, 38, 22.6, UP), B, 1, 'accent', 2.6); hole(o, oval(32, 66, 38, 13.4, UP), 4.6, 'rubber', 1, .5); P += [bevel(o, .5)]+[plate('slot', capsule(x, y, 5.6, 1.1, a), .5, 1.25, 'rubber', .15) for x, y, a in ((16.4, 36.2, .6), (47.6, 36.2, -.6), (16.4, 95.8, -.6), (47.6, 95.8, .6))]
    o = plate('inner', oval(32, 66, 37, 12.2, UP), B, -1.8, 'paint', .7); hole(o, rounded(24, 45.4, 40, 91, 3), 1.6, 'rubber', -1.8, .3); P.append(bevel(o, .3)); P += [slab(R(31.4, 40.6, 32.6, 45), -1.9, -1.3, 'dark', .1, 0)]
    P += [bevel(plate('pad', rounded(25.6, a, 38.4, b, 5), B, -1, 'paint', 1.3), .35) for a, b in ((47.4, 67.6), (74, 92))]+[slab(R(24, 68.6, 40, 73), B, -2.6, 'frame', .4, .2)]+[slab(R(29.6, a, 34.4, b), -1.1, -.5, 'frame', .25, .15) for a, b in ((50.6, 67.6), (74.2, 90.6))]+[slab(R(30.8, a, 33.2, b), -.6, -.1, 'lamp', .2, .1) for a, b in ((51.6, 66.6), (75.2, 89.6))]
    P += [slab(R(*q), -2, -.9, 'steel', .3, .15) for y in (55, 69.4) for q in pair(w, 20, y, 22.4, y+3)]+rivets([(x, y) for x in (10, 54) for y in (72, 79, 86.4)], 0, 1.3, .6, 8, 'steel')
    o = plate('low', R(-3, 112.4, 67, 119.8), B, 0, 'paint', .3); [hole(o, R(*q), 1.6, 'rubber', 0, .1) for q in pair(w, 21.8, 112, 23, 120)]; [hole(o, R(*q), .6, 'dark', 0, .1) for q in pair(w, 18, 116.4, 19.4, 117.6)+pair(w, 25.4, 116.4, 26.8, 117.6)]; P += [bevel(o, .22), fold(-3, 67, [(120.6, -1.6), (121.6, -.4), (123.6, .6), (126, .4), (127, -.6), (131, -.6)], 'paint', B)]+[slab(R(*q), -1, .9, 'frame', .3, .2) for q in pair(w, 2, 120.8, 5, 126.6)]
    return done('enwall10', P, 64, 128, back=-9)
def capsule_pts(x, y, l, r, a):
    c, s = math.cos(a), math.sin(a); q = [(l/2+r*math.cos(t), r*math.sin(t)) for t in (-UP, -UP/3, UP/3, UP)]; q += [(-u, -v) for u, v in q]; return [(x+u*c-v*s, y+u*s+v*c) for u, v in q][::-1]

def cable(line, r, x, n):
    """tube through the points of a smooth line, without the round corners of tube()"""
    Q = [p2(*p) for p in line]; rings = []
    for i, (y, z) in enumerate(Q):
        a, b = Q[max(i-1, 0)], Q[min(i+1, len(Q)-1)]; l = math.hypot(b[0]-a[0], b[1]-a[1]); u = ((a[1]-b[1])/l, (b[0]-a[0])/l)
        rings.append([(x+r*math.cos(t), y+u[0]*r*math.sin(t), z+u[1]*r*math.sin(t)) for t in (2*math.pi*k/n for k in range(n))])
    return loft('cable', rings, 'paint')
def sleeve(ys, w, o, r, x, ribs):
    """a cable in a braided sleeve: rounded ribs that lean and follow its bends. Only the side one sees, the rest lies in the bundle"""
    n = ribs*2; turn = [math.radians(a) for a in (-100, -58, -19, 19, 58, 100)]; rings = []
    at = lambda u: p2(u, float(cables.height(ys, w, u))+o)
    for i in range(-2, n+3):
        ring = []
        for a in turn:
            u = w*(i+a*cables.LEAN)/n; y, z = at(u); b, c = at(u-.5), at(u+.5); l = math.hypot(c[0]-b[0], c[1]-b[1]); q = r+(.2 if i % 2 else -.27)
            ring.append((x+q*math.cos(a), y+(b[1]-c[1])/l*q*math.sin(a), z+(c[0]-b[0])/l*q*math.sin(a)))
        rings.append(ring)
    return loft('sleeve', rings, 'paint')
# ---- bundles of cables (hoser5, gohoser_y): the curves are in cables.py
def bundle(name, floor, steps, sides, ribs=0):   # ribs: how many the thin cables have, 0 = smooth ones
    w, h, L = cables.BUNDLES[name]; scale(1, h); P = [ground(w, h, floor)]
    for kind, r, x, ys in L:
        n = steps[kind]; line = [w*k/n for k in range(-1, n+2)]; line = [(u, float(cables.height(ys, w, u))) for u in line]
        for o in (-h, 0, h):
            if any(-r < y+o < h+r for _, y in line): P.append(sleeve(ys, w, o, r, x, ribs) if ribs and kind == 'thin' else cable([(u, y+o) for u, y in line], r, x, sides[kind]))
    return done(name, P, w, h, back=-9)
def hoser5(): return bundle('hoser5', 5, dict(dark=14, thin=16, thick=24), dict(dark=6, thin=8, thick=10), ribs=cables.RIBS)
def gohoser(): return bundle('gohoser', 2.4, dict(dark=14, thin=16, thick=16), dict(dark=6, thin=8, thick=8))

# ---- cover with a tagged case and two slots, 32 x 64 (cpupanels1a)
def cpupanels1a():
    scale(2, 64); B = -4; w = 64; P = [ground(32, 64, 3)]; o = plate('cover', R(1.6, 1.6, 62.4, 126.4), B, 0, 'paint', .4); hole(o, R(14.4, 13.6, 49.6, 113.6), 1.6, 'dark', 0, .4); P.append(bevel(o, .2)); P += [slab(R(17.4, 17.4, 46.6, 61.4), -1.8, -.2, 'paint', .4, .2), slab(R(21.4, 24, 42.6, 47.6), -.3, .15, 'paint', .2, .12), slab(R(21.4, 48.6, 42.6, 54), -.3, 0, 'paint', .12, .08)]
    P += [slab(R(25, 63.4, 39, 111.4), -1.8, -.5, 'paint', .3, .16)]+[fold(a, b, [(63.4, -1.5), (88, -1.5), (111, -.7)], 'accent', -2) for a, b in ((17.4, 24), (40, 46.6))]+rivets([(32, 67.6), (32, 105.4)], -.5, 1.35, .35, 12)+rivets([(x, y) for x in (20, 44) for y in (20.4, 57.4)], -.2, .55, .22, 7)+rivets([(x, y) for x in (24.4, 39.6) for y in (26.8, 44.6)], .15, .4, .18, 6)
    P += rivets([(x, y) for x in (5.4, 58.6) for y in (5, 123)], 0, .75, .25, 8)+[slab(R(*q), -.1, .3, 'frame', .2, .12) for q in pair(w, -4, 44, 4.4, 82.6)]; return done('cpupanels1a', P, 32, 64)

# ---- control panel: a plain board above gauges and a recessed keyboard, 64 x 64 (conpanel1)
def conpanel1():
    scale(2, 64); B = -4; P = [ground(64, 64, 2.6)]; o = plate('board', R(.8, -6, 127.2, 62.6), B, 0, 'paint', .3); hole(o, R(8.6, 8.6, 19.4, 54.6), .8, 'dark', 0, .2); hole(o, poly((123.4, 18), (134, 14), (134, 50), (123.4, 46)), .9, 'dark', 0, .2)
    P += [bevel(o, .2), slab(R(10.2, 10.2, 17.8, 33), -.9, -.35, 'paint', .15, .08), slab(R(11.4, 34, 16.8, 38.4), -.9, -.2, 'steel', .15, .08), slab(R(10.4, 43.4, 18, 53.6), -.9, .1, 'steel', .5, .15)]+rivets([(118.6, y) for y in (20.4, 27.6, 34.8, 42)]+[(113.6, y) for y in (24.6, 31.8, 39)], 0, .5, .22, 6)
    o = plate('gauges', R(.8, 64, 127.2, 134), B, -.1, 'paint', .3); hole(o, R(43.6, 65.4, 83.6, 75.6), 1.4, 'rubber', -.1, .3); hole(o, R(67, 79.4, 84, 83.6), .8, 'dark', -.1, .15); hole(o, poly((15.6, 95.4), (113.4, 95.4), (113.4, 134), (15.6, 134)), 2, 'dark', -.1, .5); P.append(bevel(o, .2))
    P += [slab(R(45, 67, 82.2, 74.8), -1.4, -.3, 'steel', .2, .12)]+[slab(R(x, y, x+4.6, y+1), -.5, -.1, 'rubber', .05, 0) for x in (46.4, 76.2) for y in (70, 72.4)]
    for x, y, r, m in ((19.2, 78.6, 2.1, 'steel'), (33.4, 78.6, 2.1, 'steel'), (106.4, 79, 4.3, 'steel')): P += [bevel(cyl('rim', (-.15, *p2(x, y)), X, r, .75, 20, 'frame', r*.94), .1), cyl('face', (.5, *p2(x, y)), X, r*.78, .2, 20, m, r*.74)]
    P += [beam((103.4, 82.4), (109.4, 75.8), 1, .6, .85, 'dark', .04)]+[slab(R(14.8, 87.4, 21.2, 92), -.2, .3, 'accent', .12, .08), slab(R(22, 87.4, 25, 92), -.2, .3, 'steel', .12, .08)]
    for k in range(7):   # the coloured scale under the large gauge
        a = math.pi*(k+.5)/7; P.append(beam((106.4+11.2*math.cos(a+.18), 79+11.2*math.sin(a+.18)), (106.4+11.2*math.cos(a-.18), 79+11.2*math.sin(a-.18)), 2.6, -.2, .15, 'accent', .05))
    P += [slab(R(*q), -.2, .5, 'steel', .25, .15) for q in ((3.6, 97, 8.4, 114), (120.6, 97, 125.2, 114))]
    o = plate('desk', R(18, 98.4, 63, 126.6), B, -.6, 'frame', .25); hole(o, R(28.6, 100.8, 54.4, 109.4), .6, 'rubber', -.6, .15); P += [bevel(o, .15)]+[slab(R(x, y, x+w, y+2.4), -.7, -.15, 'lamp', .18, .06) for y in (116, 119.4, 122.8) for x, w in ((19, 4), (24.2, 4), (29.4, 4), (35.4, 7.4))]+[slab(R(45, 115.4, 62, 125.6), -.7, -.35, 'frame', .12, .08)]
    o = plate('desk', R(64.6, 98.4, 112, 126.6), B, -.6, 'frame', .25); hole(o, R(71.6, 115.6, 105.4, 124.2), .6, 'dark', -.6, .15); P += [bevel(o, .15), slab(R(73.4, 117, 79.6, 122.8), -1.2, -.6, 'lamp', .15, .06), slab(R(83.6, 117, 93, 119.4), -1.2, -.6, 'lamp', .12, .05), slab(R(83.6, 120.6, 93, 122.8), -1.2, -.6, 'lamp', .12, .05), slab(R(94.4, 117, 103, 122.8), -1.2, -.6, 'steel', .15, .08)]+rivets([(67.6, 106.4), (107.6, 106.4)], -.6, .8, .25, 10)
    return done('conpanel1', P, 64, 64)

# ---- pressed plate with a ribbed bump, a long handle ring and a bent rail, 64 x 64 (a_boxpanel_06)
def boxpanel6():
    scale(2, 64); B = -6; P = [ground(64, 64, 4.4)]; P += [slab(R(-6, -6, 134, 134), B, -2.8, 'paint', 0, 0)]
    o = plate('tub', rounded(4, 6, 124, 126, 13), B, -.4, 'paint', 4.2); [hole(o, capsule(x, 102, 5.4, 2.7, UP), .8, 'dark', -.4, .2) for x in (45.4, 57.6, 69.8, 82)]; P.append(bevel(o, .5))
    P += [slab(R(*q), B, -1.4, 'paint', .9, .3) for q in pair(128, 4.4, 38, 11, 90)]; o = plate('bump', rounded(38, 16.4, 90, 41, 5), -.6, .2, 'paint', .5); [hole(o, capsule(x, 29.4, 11, 3.6, UP), 1.7, 'rubber', .2, 1.1) for x in (47.4, 58.4, 69.4, 80.4)]; P.append(bevel(o, .25))
    o = plate('ring', oval(63.6, 54, 42, 12, 0), -.6, .5, 'paint', 1.4); hole(o, oval(63.6, 54, 38, 5.6, 0), 1.5, 'dark', .5, .3); P += [bevel(o, .3)]+[slab(R(*q), -.6, .3, 'frame', .4, .2) for q in ((28.4, 50.4, 32.4, 57.6), (94.8, 50.4, 98.8, 57.6))]+[slab(R(58, 43, 69, 45.6), 0, .75, 'frame', .2, .12)]
    P += [tube([(4, 52), (4, 14), (14, 4), (114, 4), (124, 14), (124, 52)], 2.6, -.9, 'frame', 10, 9, 4)]+[slab(R(*q), B, .3, 'frame', .4, .25) for q in ((52, -2, 78, 8.6), (.4, 23, 8.4, 33), (119.6, 23, 127.6, 33))]+[slab(R(*q), -.5, 0, 'dark', .1, 0) for q in pair(128, 18.6, 20.6, 20, 25)+pair(128, 18.6, 29, 20, 33)]
    P += [slab(R(48, 109.6, 80, 134), B, -.2, 'paint', .5, .3)]; return done('boxpanel6', P, 64, 64, back=-9)

# ---- plastic crate: front, back, lid and floor side by side, 96 x 96 (sopbox1)
def sopcrate():
    scale(128/96, 96); B = -3.4; P = [ground(96, 96, 1.6)]+[slab(R(*q), B, 0, 'frame', .2, .12) for q in ((-6, -6, 1.8, 134), (62.2, -6, 65.8, 134), (126.2, -6, 134, 134), (1, -6, 63, 1.8), (65, -6, 127, 1.8), (1, 62, 63, 65.6), (65, 62, 127, 65.6), (1, 126.2, 63, 134), (65, 126.2, 127, 134))]
    for a in (0, 64):
        P += [slab(R(x0+a, 7.6, x1+a, 55.8), B, -.35, 'paint', .8, .2) for x0, x1 in ((2.6, 11.4), (52.6, 61.4))]+[slab(R(x0+a, y, x1+a, y+5.4), B, 0, 'accent', .25, .15) for x0, x1 in ((2.4, 11.6), (52.4, 61.6)) for y in (2.4, 56.2)]
        o = plate('front', R(12.4+a, 2.4, 51.6+a, 61.4), B, -.1, 'paint', .35)
        if a: [hole(o, R(q, y, q+1.2, y+4.8), .7, 'rubber', -.1, .1) for j, y in enumerate((14.4, 19.8, 25.8, 31.4, 37)) for q in ([79, 90.4, 101.8, 113.2] if j % 2 == 0 else [84.6, 96, 107.4])]; [hole(o, R(*q), .7, 'rubber', -.1, .1) for q in ((79.6, 9.4, 89, 10.6), (104, 9.4, 113.4, 10.6))]; P.append(bevel(o, .18)); P += [slab(R(76.4, 11.8, 115.6, 12.8), -.2, .15, 'frame', .1, .06), slab(R(88.4, 51.6, 106, 57.4), -.2, .05, 'paint', .06, .04)]
        else: [hole(o, R(x, 37, x+1.2, 41.8), .7, 'rubber', -.1, .1) for x in (14.4, 25.8, 37.2, 48.4)]; hole(o, R(26.4, 4.8, 38, 11), 1.1, 'rubber', -.1, .2); [hole(o, R(x, 5, x+2.2, 9.6), .7, 'rubber', -.1, .1) for x in (15.6, 46.2)]; P.append(bevel(o, .18)); P += [slab(R(16, 12.6, 48, 28.2), -.2, .15, 'paint', .1, .06), slab(R(23, 51.4, 41.8, 58.4), -.2, .08, 'paint', .06, .04), slab(R(28, 10.4, 36.4, 11.6), -.3, .2, 'frame', .15, .1)]
    o = plate('lid', R(2.6, 66.4, 61.4, 125.4), B, -.05, 'paint', .35); hole(o, R(10, 74, 54, 117.4), .7, 'paint', -.05, .4); [hole(o, R(*q), .8, 'rubber', -.05, .15) for q in ((26.6, 67, 37.6, 68.8), (26.6, 122.6, 37.6, 124.4), (3.6, 89.8, 5.2, 101), (58.8, 89.8, 60.4, 101))]; P += [bevel(o, .18), slab(R(12.6, 76.6, 51.4, 114.8), -.8, -.15, 'paint', .3, .16)]+rivets([(x, y) for x in (6.8, 57.2) for y in (70.4, 121.2)], -.05, 1.1, .3, 12, 'rubber')+rivets([(x, y) for x in (15, 49) for y in (79, 112.4)], -.15, .35, .15, 6, 'frame')
    for x0, x1 in ((66.6, 94.2), (97.8, 125.4)):
        for y0, y1 in ((66.4, 94), (97.4, 125.4)): o = plate('tray', R(x0, y0, x1, y1), B, -.1, 'paint', .3); hole(o, R(x0+3.4, y0+3.4, x1-3.4, y1-3.4), 1.2, 'frame', -.1, 1.6); P.append(bevel(o, .18))
    return done('sopcrate', P, 96, 96)

# ---- server cabinets: a mesh door with a column, a pale cabinet and its sides, 192 x 96 (servertex1)
def servertex1():
    scale(128/96, 96); B = -4; P = [ground(192, 96, 2.8)]; o = plate('door', R(-3, -3, 40.4, 83), B, 0, 'paint', .3); [hole(o, R(6.8, y, 37, y+1.4), .8, 'rubber', 0, .1) for y in (7.6, 12.6, 17.8)]; hole(o, R(3.4, 27.4, 39, 61.6), .9, 'rubber', 0, .15); hole(o, R(3.4, 64.4, 39, 82), .9, 'rubber', 0, .15); P.append(bevel(o, .2))
    o = plate('door', R(-3, 89.4, 40.4, 120.6), B, 0, 'paint', .3); hole(o, R(3.4, 93.4, 39, 119), .9, 'rubber', 0, .15); P.append(bevel(o, .2)); P += [slab(R(3.8, y, 38.6, y+1), -1, -.3, 'dark', .1, 0) for a, b in ((28.6, 61), (65.4, 82), (94.6, 119)) for y in [a+1.9*k for k in range(int((b-a)/1.9))]]
    P += [slab(R(-3, 83.4, 74, 89), B, .3, 'steel', .4, .22), bevel(plate('column', rounded(42, 1.4, 61.6, 118, 2.4), B, .3, 'paint', .6), .25)]+[slab(R(45, 21.6, 59, 25), .2, .5, 'rubber', .1, .05), slab(R(47, 15, 57, 18.8), .2, .55, 'steel', .15, .1), slab(R(46, 67.8, 58, 74), .2, .5, 'steel', .15, .1), slab(R(47.4, 69, 56.6, 72.8), .45, .55, 'dark', .02, 0)]+[slab(R(44, y, 60, y+3.6), .2, .9, 'steel', .3, .18) for y in (76, 93)]+[slab(R(46.2, y, 58, y+3.2), .2, 1, 'accent', .3, .18) for y in (81, 88.2)]+[slab(R(x, 28, x+2.6, 33), .2, .5, 'steel', .12, .08) for x in (44, 57)]+[slab(R(49, y, 55, y+.8), .2, .4, 'dark', .05, 0) for y in (32, 38, 45, 53)]+[slab(R(42, 105, 61.6, 109), .2, .55, 'frame', .15, .1)]
    P += [slab(R(63, -3, 73.6, 120.6), B, 0, 'paint', .4, .25), slab(R(67.4, 50.6, 72.6, 71.4), -.1, .5, 'steel', .3, .2)]
    o = plate('cabinet', R(75, -3, 117.8, 120.6), B, .2, 'paint', .6); hole(o, poly((87, 8.4), (112, 8.4), (115, 11.4), (115, 26.6), (112, 29.6), (87, 29.6), (84, 26.6), (84, 11.4)), 1.2, 'frame', .2, .7); [hole(o, R(*q), .7, 'rubber', .2, .1) for q in ((87, 33.8, 93, 34.8), (107, 33.8, 113, 34.8), (99, 102.8, 114.8, 104), (99, 116, 114.8, 117.2))]; P.append(bevel(o, .28))
    P += [slab(R(87, 11, 112.4, 27), -1.1, -.7, 'paint', .15, .1), pp(.1, ((86, 40.6), (114.6, 40.6), (100.4, 55)), .5, 'accent', .15, .1)]+[slab(R(99.6+3*(j % 2)+6*k, 78+2.05*j, 102.4+3*(j % 2)+6*k, 79.1+2.05*j), .1, .32, 'rubber', .03, 0) for j in range(10) for k in range(3 if j % 2 == 0 else 2)]
    P += [slab(R(119, -3, 129.6, 120.6), B, -.2, 'frame', .4, .25), slab(R(130.6, -3, 190.8, 120.6), B, 0, 'paint', .5, .3)]+[fold(135, 187, [(y, -.1), (y+1.6, .35), (y+4.4, .35), (y+6, -.1)], 'paint', -.3) for y in [12+9*k for k in range(12)]]+[slab(R(x, y, x+1.6, y+14), -.3, .6, 'rubber', .2, .12) for x, y in ((123, 2.6), (123, 104))]+[slab(R(x, 4.4, x+13, 5.8), -.1, .6, 'rubber', .2, .12) for x in (132.6, 175)]
    P += [slab(R(-3, 121.6, 190.8, 131), B, -.6, 'accent', .3, .2)]+[slab(R(*q), B, 0, 'paint', .4, .25) for q in ((192.4, -3, 233.4, 63.2), (234.6, -3, 259, 63.2), (201.4, 64.8, 246.4, 131))]+[slab(R(*q), B, -.2, 'frame', .4, .25) for q in ((192.4, 64.8, 200.4, 131), (247.4, 64.8, 259, 131))]; return done('servertex1', P, 192, 96)
