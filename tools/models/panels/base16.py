# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the sixteenth batch: a hatch wall, a rusty building front, a machinery floor, cave stairs, girders, treads and trims.
Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule
from base6 import rivets
from base12 import regular
from base13 import pp, mirror
from walls import scale, tube

# ---- a hatch with two six sided locks over a rounded ledge and two doors, 224 x 224 (snpanel8). Drawn 128 x 128, radii are world units
def snpanel8():
    scale(128/224, 224); B = -7; P = [ground(224, 224, 6.8)]; both = lambda pts: (pts, mirror(pts, 128)); hexagon = lambda x, y, r: [(x-r, y), (x-r*.5, y-r*.8), (x+r*.5, y-r*.8), (x+r, y), (x+r*.5, y+r*.8), (x-r*.5, y+r*.8)]
    P += [slab(R(-1, -1, 129, 5), B, -.8, 'paint', .6, .4), fold(-1, 129, [(5.6, -3.4), (8, -1.4), (9, -.4), (10.4, -.4), (11.4, -2)], 'frame', B)]
    o = plate('hatch', R(5, 12, 123, 55, 2.4), B, 0, 'paint', 1.0)
    for x in (19.4, 108.6): hole(o, poly(*hexagon(x, 40.6, 9.6)), 2.6, 'dark', 0, 1.0)
    for q in both([(57.6, 14), (59, 14), (59, 51), (57.6, 51)]): hole(o, poly(*q), 1.1, 'dark', 0, .3)
    hole(o, R(11.4, 14, 24.8, 16.8, .4), 1.4, 'rubber', 0, .4); P.append(bevel(o, .5))
    P += [pp(B, hexagon(x, 40.6, 7.4), .4, 'frame', 1.0, .5) for x in (19.4, 108.6)]
    for q in both([(28.6, 37.6), (41.6, 37.6), (41.6, 38.8), (33, 38.8), (29.6, 42), (27.4, 41)]): P.append(pp(-.4, q, 1.3, 'frame', .4, .3))
    P += [cyl('ring', (-.2, *p2(64, 40.6)), X, 6.2, 1.2, 24, 'frame', 5.4), cyl('eye', (.9, *p2(64, 40.6)), X, 4, .4, 20, 'dark', 3.8)]+[slab(R(x, y, x+.8, y+3.4, .2), -.1, .5, 'dark', .1, 0) for x, y in ((63.6, 31), (63.6, 46.8), (18.4, 27.6), (108.8, 27.6))]
    P += rivets([(x, y) for x in (8.4, 50, 78, 119.6) for y in (14.4, 52.6)], 0, .8, .4, 7, 'steel')
    o = plate('band', R(-1, 56, 129, 63.4), B, -1.6, 'paint', .6)
    for q in both([(13.6, 57.4), (24.8, 57.4), (24.8, 62.8), (13.6, 62.8)]): hole(o, poly(*q), 3, 'dark', -1.6, .3)
    P += [bevel(o, .4)]+[slab(R(x, 53.6, x+8, 61.6, .6), B, 1.2, 'frame', .8, .45) for x in (15.2, 104.8)]
    P += [fold(-1, 129, [(64, -5.6), (65.4, -1), (67.4, .9), (69.8, .9), (71.6, -.8), (72.4, -3.6), (74, -4.4), (75, -2.4), (76.4, -2.4)], 'frame', B)]
    for m in (0, 1):
        q = lambda *z: mirror(z, 128) if m else list(z); P.append(pp(B, q((14, 78.6), (57.2, 78.6), (57.2, 103), (10.4, 103), (17.4, 97), (17.4, 84), (13.4, 80)), 0, 'paint', .9, .5))
        P += [pp(-.1, q((18, 83), (57.2, 83), (57.2, 84.2), (18, 84.2)), .7, 'frame', .2, .15), pp(-.1, q((18, 79.4), (38, 79.4), (38, 81.8), (18, 81.8)), .35, 'steel', .1, 0)]
        c = q((6.4, 79.4), (9.2, 79.4), (13.8, 85), (13.8, 95), (9.2, 100.6), (6.4, 100.6)); P.append(pp(B, c, -.6, 'frame', .9, .45)); P += rivets([(128-x, y) if m else (x, y) for x, y in ((8, 82.4), (11.4, 86.4), (8.2, 90), (11.4, 93.8), (8, 97.6))], -.6, 1.7, .9, 10, 'steel')
        P += [slab(R(*((119, 81.6, 121, 98.6) if m else (2, 81.6, 4, 98.6))), B, -1.8, 'frame', .4, .25)]
    P += [slab(R(18.8, 86.4, 28.4, 88, .3), -.1, .4, 'steel', .1, 0), cyl('dish', (-.2, *p2(103, 91.4)), X, 8.4, 1.6, 28, 'frame', 6.2), cyl('cup', (1.2, *p2(103, 91.4)), X, 4.6, .5, 20, 'dark', 4), cyl('pin', (1.6, *p2(103, 91.4)), X, 1.8, .6, 12, 'steel', 1.4)]
    o = plate('foot', R(6, 104.4, 122, 125.6, 1), B, .3, 'paint', 1.2)
    for x in (9.4, 18.8, 104.6, 114): hole(o, R(x, 109.4, x+3, 111.4), 2, 'rubber', .3, .2)
    P += [bevel(o, .5), slab(R(-1, 126.6, 129, 129), B, -1.6, 'frame', .4, .3)]+[slab(R(x, 7, x+2.6, 125), B, -3, 'dark', .4, 0) for x in (.8, 124.6)]; return done('snpanel8', P, 224, 224, back=-9)

# ---- the front of a rusty building with rows of slots, 128 x 256 (a_redskybuilding3). Drawn 64 x 128, radii are world units
def redskybuilding3():
    scale(.5, 256); B = -7; P = [ground(128, 256, 6.8)]
    def slots(o, x0, x1, y, n, x=0, d=1.8): w = (x1-x0)/n; [hole(o, R(x0+w*k+.25, y, x0+w*(k+1)-.25, y+1), d, 'rubber', x, .15) for k in range(n)]
    P += [slab(R(-1, -1, 65, 2), B, -.6, 'frame', .5, .35), slab(R(-1, 2.6, 44.4, 9.6), B, -1.6, 'paint', .5, .3), slab(R(45, 2.6, 65, 9.6), B, -1.6, 'paint', .5, .3), slab(R(.6, 10.2, 32, 13.8), B, .3, 'paint', .6, .35), fold(33.6, 62.6, [(10.2, -.9), (10.9, .7), (11.8, .7), (12.1, .1), (12.6, .7), (13.4, .7), (14, -.9)], 'frame', B), slab(R(-1, 10, 65, 14.2), B, -2.4, 'dark', .1, 0)]
    for a, b in ((-1, 11.8), (12.4, 55.6), (56.2, 65)):   # swelling band
        o = fold(a, b, [(14.8, -3.2), (17, -.8), (20, .2), (30, .2), (32, -.4), (36.6, -2.6), (38.6, -3)], 'paint', B)
        for y in (22.4, 26.4): slots(o, 21.4, 47, y, 6, .2) if a == 12.4 else slots(o, *((7, 10.4) if a < 0 else (58.4, 61.8)), y, 1, .2)
        P.append(o)
    for x in (14, 47.8):
        P.append(pp(-.2, ((x, 17), (x+6.4, 17), (x+6.4, 21), (x+5.4, 22.6), (x+5.4, 28), (x+4.2, 29.4), (x+2, 29.4), (x+1, 28), (x+1, 22.6), (x, 21)), 1.7, 'frame', .7, .45)); P.append(slab(R(x+1.8, 23, x+4.6, 27.4, .3), 1.6, 2.1, 'paint', .3, .2))
    P += [slab(R(x, 32.6, x+4.2, 35, .3), -2.2, .9, 'steel', .5, .3) for x in (1.4, 6.4, 14, 19.2, 29.8, 34.8, 45.4, 50.4, 58)]
    for a, b, V in ((.4, 35.8, ((3.4, 16), (20.4, 33))), (39, 63.4, ((42.6, 59),))):
        o = fold(a, b, [(39.4, -2.8), (42.4, -.4), (44, 0), (54.8, 0)], 'paint', B)
        for p, q in V: hole(o, R(p, 52.2, q, 54), 2.6, 'rubber', 0, .4)
        P.append(o); P += [slab(R(p-.8, 50.8, q+.8, 52), -.1, .9, 'frame', .5, .2) for p, q in V]+rivets([(x, 43.4) for x in (a+1.4, b-1.4)], 0, 1, .5, 7, 'steel')
    P += [slab(R(36.4, 39.2, 38.4, 129), B, -3.4, 'dark', .3, .15)]+[slab(R(36.2, y, 38.6, y+4), B, -1.4, 'frame', .5, .25) for y in (55, 66, 78, 89, 101)]
    for y, V in ((55.6, ((3, 15.4, 5), (17, 34.4, 7))), (66, ((3, 12.8, 4), (25, 34.4, 4)))):   # two bright grilles
        o = plate('grille', R(1.2, y, 35.4, y+8.2), B, .5, 'paint', .5)
        for p, q, n in V: [slots(o, p, q, y+t, n, .5) for t in (1.4, 5.4)]
        P += [bevel(o, .32)]+[slab(R(x, y+8.4, x+6, y+10), B, .1, 'steel', .4, .25) for x in (4, 13, 24)]
    P += [slab(R(39, 55.4, 48.4, 63.4), B, -.9, 'paint', .5, .3), slab(R(41.4, 56.4, 46.8, 62.4, .4), -1, .1, 'frame', .4, .25), slab(R(49, 55.4, 65, 63.4), B, -1.6, 'paint', .4, .25)]+[slab(R(x, 56, x+.7, 62.8), -1.7, -1, 'frame', .1, 0) for x in (53, 57, 61)]
    P += [pp(B, ((39, 66.4), (43.4, 64.6), (65, 64.6), (65, 75.6), (43.4, 75.6), (39, 71.4)), -.7, 'paint', .8, .45), pp(-.8, ((42, 69.4), (52, 69.4), (54, 71.2), (54, 72.4), (42, 72.4)), .1, 'frame', .4, .25)]; o = plate('box', R(59.4, 67.4, 63.4, 72.6, .3), -.8, .7, 'frame', .4); hole(o, R(60.2, 69, 62.6, 71), 1.2, 'rubber', .7, .1); P.append(bevel(o, .25))
    for a, b, V in ((.4, 35.8, ((1.2, 6, 2), (7.4, 29.6, 8), (30.8, 35, 2))), (39, 55.6, ((40, 55, 5),))):
        o = fold(a, b, [(76.8, -2.6), (79, -.2), (80, 0), (100.4, 0)], 'paint', B)
        for y in (81, 84.6): [slots(o, p, q, y, n) for p, q, n in V]
        for y in (95.6, 99): [slots(o, *z, y, k) for *z, k in ([(2.4, 17.8, 5), (20.4, 34.8, 5)] if a < 1 else [(40, 55, 5)])]
        P.append(o)
    P += [slab(R(-1, 89.8, 65, 90.8), -.2, .5, 'dark', .15, 0), slab(R(6.8, 89, 30.4, 93.4), -.1, .8, 'frame', .4, .25)]+[slab(R(x, 88.4, x+3.4, 92.6, .4), -.2, 1.8, 'steel', .6, .35) for x in (1.8, 32, 39.8, 51.8, 58.2)]
    o = fold(.8, 35.2, [(101.4, -.2), (102.4, .8), (112, .8), (118, .2), (127.4, -.8)], 'paint', B); [slots(o, p, q, y, n, .8) for y in (104.6, 108) for p, q, n in ((4.6, 15.8, 4), (21.6, 33, 6))]; P.append(o); P += [slab(R(x, 102, x+1.8, 107), .6, 1.6, 'steel', .4, .2) for x in (1.6, 32.8)]
    o = fold(39, 55.6, [(101.4, -.2), (102.2, 0), (112, 0), (127.4, -1)], 'paint', B); [slots(o, 40, 55, y, 4) for y in (104.6, 108)]; P.append(o); P += [slab(R(56.6, 77, 65, 127.4), B, -1.2, 'paint', .5, .3)]; return done('redskybuilding3', P, 128, 256, back=-9)

# ---- a floor of interlocking machine covers between two rails, 64 x 64 (track). Drawn 128 x 128, one half repeats twice
def track():
    scale(2, 64); B = -4; P = [ground(64, 64, 3.8, 'paint')]+[slab(R(x, -2, x+11.6, 130), B, .3, 'frame', .35, .2) for x in (23, 93.4)]
    for y in (-64, 0, 64):
        P += [pp(B, ((37, y+58), (37, y+36), (42, y+28), (54, y+28), (54, y+41), (74, y+41), (74, y+28), (86, y+28), (91, y+36), (91, y+58), (91, y+90), (86, y+90), (80.6, y+48.6), (47.4, y+48.6), (42, y+90), (37, y+90)), -.3, 'paint', .5, .25), slab(R(46, y+50, 82, y+92, 1), B, -.8, 'paint', .5, .25)]
        P += [fold(54.6, 73.4, [(y+26.6, -1.2), (y+28, .1), (y+31, .1), (y+40, -1.6), (y+45.6, -2.4)], 'frame', B), slab(R(53, y+59, 75, y+91, 1), -.9, -.2, 'paint', .35, .2)]+rivets([(x, y+q) for x in (57.4, 70.6) for q in (62.4, 85.6)], -.2, .55, .22, 6, 'steel')
        for m in (0, 1):
            q = lambda *z: mirror(z, 128) if m else list(z); P += [pp(B, q((-2, y+5), (18, y+5), (22, y+9), (22, y+52), (15, y+60), (-2, y+60)), -.4, 'paint', .5, .25), pp(-.5, q((13, y+19), (19.4, y+19), (19.4, y+40.6), (13, y+40.6)), .15, 'frame', .35, .2)]
    return done('track', P, 64, 64)

# ---- riveted cave plates: six wide planks over four narrow ones, two side by side, 128 x 128 (s_stairs)
def s_stairs():
    scale(1, 128); B = -3; P = [ground(128, 128, 2.8)]; rows = [(16*k, 16) for k in range(6)]+[(96+8*k, 8) for k in range(4)]; tilt = (0, .25, -.15, .1, -.2, .2, -.1, .15, 0, -.2)
    for i, (y, h) in enumerate(rows):
        for j, x in enumerate((0, 64)): t = tilt[(i+5*j) % 10]; P.append(bevel(fold(x+.5, x+63.5, [(y+.5, -.5), (y+1.5, t*.6), (y+h-1.6, .2+t*.6), (y+h-.5, -.4)], 'paint', B), .22)); P += rivets([(x+a, y+h/2) for a in ((3.4, 60.6) if h > 8 else ())], t*.6, .8, .4, 7, 'frame')
    return done('s_stairs', P, 128, 128)

# ---- yellow girder with two rows of bolts at its ends, 64 x 16 (a_sfltrim7)
def sfltrim7y():
    scale(1, 16); B = -2.4; return done('sfltrim7y', [ground(64, 16, 2.2, 'paint'), slab(R(-1, -1, 65, 1.9), B, .3, 'paint', .3, .2), slab(R(-1, 13.4, 65, 17), B, .3, 'paint', .3, .2), slab(R(-1, 2.6, 65, 12.8), B, -.8, 'paint', .3, .15)]+rivets([(x, y) for x in (2.6, 5.6, 8.6, 11.6, 52.4, 55.4, 58.4, 61.4) for y in (4.2, 11.4)], -.8, .85, .5, 7, 'paint'), 64, 16)

# ---- warning board with a rail and two clamps, 128 x 32 (mcityb12)
def mcityb12():
    scale(1, 32); B = -3.4; o = plate('board', R(-1, 1.2, 129, 28.6), B, 0, 'paint', .4); [hole(o, R(x, 13, x+1.7, 19.2, .3), 1.2, 'rubber', 0, .15) for x in (21.6, 37, 90, 105.6)]; P = [ground(128, 32, 3.2), bevel(o, .3), slab(R(-1, 29.4, 129, 33), B, -.7, 'frame', .3, .2), slab(R(-1, 23, 129, 24.8), -.2, .8, 'steel', .3, .2)]
    for x in (29.2, 97.2):
        o = plate('clamp', capsule(x, 12.4, 9.6, 3.8, math.pi/2), -.4, 1, 'frame', .5); hole(o, capsule(x, 9, 4, 2.1, math.pi/2), 1, 'dark', 1, .3); P += [bevel(o, .28), slab(R(x-4.4, 17.4, x+4.4, 30.6, 1), -.4, 1.5, 'frame', .5, .28), cyl('hub', (1.4, *p2(x, 19.8)), X, 2.9, .7, 18, 'steel', 2.4), cyl('eye', (2, *p2(x, 19.8)), X, 1.5, .25, 12, 'dark', 1.4), slab(R(x-3.2, 25.4, x+3.2, 28.6, .3), 1.4, 1.9, 'dark', .2, .1)]
    return done('mcityb12', P, 128, 32)

# ---- beam with one painted flange, 16 x 128 (a_cavfgirder2_d02b and its sisters)
def cavfgirder2():
    scale(1, 128); B = -3; P = [ground(16, 128, 2.8), slab(R(-1, -1, 4.8, 129), B, .2, 'paint', .35, .2), slab(R(11.2, -1, 17, 129), B, .2, 'paint', .35, .2), slab(R(5.2, -1, 10.8, 129), B, -1.3, 'frame', .2, .1)]
    P += [slab(R(x, y-.7, x+2, y+.7, .2), 0, .55, 'steel', .15, .1) for x in (1.4, 12.4) for y in (31.6, 63.4, 91.4)]+rivets([(8, y) for y in (8.6, 63, 118.6)], -1.3, .9, .5, 8, 'steel')+[slab(R(6.2, y, 9.8, y+7), B, -.2, 'frame', .35, .2) for y in (-3, 124)]; return done('cavfgirder2', P, 16, 128)

# ---- dark plate between two rolled edges, 64 x 32 (sfltrim7)
def sfltrim7():
    scale(1, 32); B = -3; P = [ground(64, 32, 2.8), slab(R(-1, 4.8, 65, 27.4), B, -1.2, 'paint', .3, .2)]+[fold(-1, 65, [(y, -.9), (y+.8, .3), (y+2.8, .3), (y+3.6, -.9)], 'frame', B) for y in (.3, 28.1)]
    P += [slab(R(x, 5.2, x+1.4, 27), -1.3, -.6, 'paint', .3, .15) for x in (15.3, 47.3)]+rivets([(x, y) for x in (8, 24, 40, 56) for y in (7.6, 24.6)], -1.2, .75, .35, 7, 'frame'); return done('sfltrim7', P, 64, 32)

# ---- service panel with a label window between two latches, 64 x 36 (conpanel6). Drawn 128 x 128 and squeezed like the picture
def conpanel6():
    scale(2, 36); y_ = 72/128; r = lambda x0, y0, x1, y1, c=0: R(x0, y0*y_, x1, y1*y_, c); f = lambda *q: [(x, y*y_) for x, y in q]; B = -3
    o = plate('body', r(-2, -2, 130, 61.4), B, 0, 'paint', .3); hole(o, r(9, 14.4, 119, 60), 1.6, 'dark', 0, .2); P = [ground(64, 36, 2.8), bevel(o, .2), slab(r(-2, 63.6, 130, 126), B, 0, 'paint', .3, .2)]
    P += [slab(r(18, 17.4, 110, 22, .4), -1.7, .1, 'frame', .25, .15), slab(r(16, 17, 22.6, 27), -1.7, .4, 'frame', .25, .15), slab(r(105.4, 17, 112, 27), -1.7, .4, 'frame', .25, .15), slab(r(31, 28, 97, 34), -1.7, -.4, 'steel', .15, .1)]
    P += [slab(r(10.4, 38, 30, 59), -1.7, -.1, 'paint', .25, .15), slab(r(98, 38, 117.6, 59), -1.7, -.1, 'paint', .25, .15), pp(-1.7, f((32, 37), (96, 37), (96, 42), (93, 45), (93, 53), (96, 56), (96, 59), (32, 59), (32, 56), (35, 53), (35, 45), (32, 42)), -.3, 'frame', .25, .15), slab(r(52, 42.4, 76, 54, .4), -.4, .1, 'steel', .15, .1)]
    P += [beam((16, 44*y_), (24.6, 54*y_), 1.6, -.2, .35, 'dark', .1), beam((112, 44*y_), (103.4, 54*y_), 1.6, -.2, .35, 'dark', .1), slab(r(9, 65, 119, 75.4), -.1, .4, 'frame', .25, .15), slab(r(44, 67, 83, 73), .3, .6, 'rubber', .1, 0), slab(r(104, 66.6, 116, 73.8), .3, .75, 'steel', .15, .1), cyl('knob', (.3, *p2(93.6, 70*y_)), X, 1.1, .45, 12, 'frame', .9)]
    P += [slab(r(13+5*k, 66.8+2.9*j, 17+5*k, 68.8+2.9*j), .3, .6, 'lamp', .05, 0) for k in range(4) for j in range(2 if k < 3 else 1)]+[slab(r(a, 68.6, b, 71.4), .5, .66, 'lamp', .03, 0) for a, b in ((46, 52), (54, 65), (68, 81))]+[slab(r(-1, 80, 3.4, 113), -.1, .5, 'frame', .2, .12)]; return done('conpanel6', P, 64, 36)

# ---- tread with raised lozenges over a warning edge, 80 x 20 (a_diamondstairs). Drawn 128 x 32
def diamondstairs():
    scale(1.6, 20); B = -2; q = ((3.4, 4), (43.6, 4), (48.4, 8.6), (79.6, 8.6), (84.4, 4), (124.6, 4), (124.6, 21.8), (3.4, 21.8)); o = plate('board', R(-1, -1, 129, 24.6), B, 0, 'frame', .15); hole(o, poly(*q), .5, 'paint', 0, .3); P = [bevel(o, .15), slab(R(-1, 25, 129, 33), B, -.1, 'paint', .2, .15)]
    for i in range(25):
        for j in range(4):
            x, y = 6.4+4.8*i, 6.2+4.4*j
            if 41 < x < 87 and y < 11: continue
            P.append(beam((x-1.3, y+(1.0 if (i+j) % 2 else -1.0)), (x+1.3, y-(1.0 if (i+j) % 2 else -1.0)), 1.05, -.55, -.12, 'steel', .16))
    return done('diamondstairs', [ground(80, 20, 1.8)]+P, 80, 20)

# ---- rusty panel: a deep vent, a framed plate and a pipe loop around a small grille, 64 x 128 (a_bluetex1e2)
def bluetex1e2():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8)]; o = plate('body', R(-1, 2.4, 65, 104.8), B, 0, 'paint', .4); hole(o, R(8.4, 8, 56, 32, 1), 1.4, 'paint', 0, 1.0); hole(o, R(11.6, 13.4, 52.4, 27.4, .5), 4, 'rubber', 0, .8); hole(o, R(10.4, 69.4, 53.6, 103, 1.6), 1.7, 'paint', 0, 1.2); P += [bevel(o, .32), slab(R(-1, -2, 65, 1.6), B, -.8, 'frame', .4, .25)]
    P += [fold(13, 51, [(15.2+2.9*k, -3.4), (16+2.9*k, -1.2), (17+2.9*k, -1.6), (17.4+2.9*k, -3.4)], 'frame', -4.6) for k in range(4)]+[slab(R(16.4, 76.6, 47.6, 93, .8), -1.8, .3, 'paint', .6, .35), slab(R(14.6, 74, 49.4, 76), -1.8, -.2, 'frame', .4, .2)]+rivets([(x, y) for x in (19, 45) for y in (79, 90.6)], .3, .7, .35, 7, 'steel')+rivets([(x, y) for x in (3, 61) for y in (5.4, 50, 101.6)], 0, .8, .4, 7, 'steel')
    P += [slab(R(x, y, x+2, y+7, .3), -.1, .7, 'frame', .25, .15) for x in (3, 59) for y in (82, 96)]+[slab(R(-1, 105.8, 65, 111), B, -.9, 'paint', .4, .25), slab(R(-1, 112, 65, 118.6), B, -1.7, 'paint', .4, .25), slab(R(-1, 119.4, 65, 129), B, -1.1, 'paint', .4, .25)]
    for m in (0, 1): q = [(9.6, 107), (9.6, 111.6), (14.6, 116.6), (14.6, 126)]; P.append(tube([(64-x, y) for x, y in q] if m else q, .75, -.1, 'frame', 8, 6, 3))
    o = plate('grille', R(19.6, 119, 44.4, 126.4, .8), -1.3, 0, 'frame', .4); hole(o, R(21, 120.6, 43, 125, .3), 1, 'rubber', 0, .2); P += [bevel(o, .25)]+[slab(R(22+2*k, 120.8, 22.8+2*k, 124.8), -.9, -.15, 'frame', .1, 0) for k in range(11)]; return done('bluetex1e2', P, 64, 128)

# ---- plain plate under a ledge, with three catches, 64 x 32 (bluetex3k2)
def bluetex3k2():
    scale(1, 32); B = -2.6; return done('bluetex3k2', [ground(64, 32, 2.4), slab(R(-1, -1, 65, 1.6), B, .3, 'frame', .3, .2), slab(R(-1, 2.2, 31.7, 29), B, -.3, 'paint', .35, .2), slab(R(32.3, 2.2, 65, 29), B, -.3, 'paint', .35, .2), fold(-1, 65, [(29.6, -1), (30.4, .2), (31.6, .2), (32.4, -.6)], 'frame', B)]+[slab(R(x, 2.6, x+1.3, 4.8, .2), -.4, .5, 'steel', .2, .12) for x in (5.4, 26.6, 48)]+rivets([(x, 26.8) for x in (3, 29, 35, 61)], -.3, .6, .3, 6, 'frame'), 64, 32)

# ---- track of links held by pins between two rails, 48 x 24 (a_treadpanel). Drawn 64 x 32
def treadpanel():
    scale(4/3, 24); B = -3; P = [ground(48, 24, 2.8)]+[slab(R(x, -1, x+5, 33), B, .2, 'frame', .35, .2) for x in (-1, 60)]
    for y in (-16, 0, 16): P += [fold(6.6, 57.4, [(y+6.6, -2), (y+8, -.5), (y+9.6, -.1), (y+16.4, -.1), (y+18, -.6), (y+19, -2)], 'paint', B), beam((7, y+5), (57, y+5), 1.7, -1.9, -.9, 'frame', .3)]+[slab(R(x, y+2.2, x+3.4, y+9.6, .4), -1.6, .35, 'steel', .4, .22) for x in (10.6, 50)]
    return done('treadpanel', P, 48, 24)

# ---- hammered iron between two riveted flat bars, 128 x 32 (tinnytrim)
def tinnytrim():
    scale(1, 32); B = -2.6; return done('tinnytrim', [ground(128, 32, 1.1, 'paint'), slab(R(-1, .4, 129, 4.4), B, .1, 'frame', .35, .2), slab(R(-1, 27.6, 129, 31.6), B, .1, 'frame', .35, .2)]+[slab(R(x-1.7, y-1.4, x+1.7, y+1.4), 0, .9, 'frame', 1.1, 0) for x in (0, 32, 64, 96, 128) for y in (2.4, 29.6)], 128, 32)
