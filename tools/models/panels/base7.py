# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the seventh batch: engine blocks, EnPro's braced hatch and slotted column, a server cabinet, pipes behind
clamps, a wire mesh one can look through, and plain plates. Drawn like base6.py, x to the right and y down."""
import math
from base import *
from base3 import boxes
from base5 import fold, round_beam, capsule, lean
from base6 import frame, rivets
from walls import scale

# ---- three braces over a barred vent (enwall4)
def enwall4():
    scale(1, 128); B = -4.6; P = [ground(128, 128, 4.4)]
    o = plate('top', poly((20, 2.4), (108, 2.4), (119, 10), (119, 15.4), (8, 15.4), (8, 10)), B, -.3, 'paint', .8)
    for x in (39, 52, 77, 90): hole(o, capsule(x, 9.4, 7.4, .7, -math.pi/4), 1, 'dark', -.3)
    P += [bevel(o, .3), slab(R(-4, -4, 132, 2), B, -1.7, 'frame', w=.3)]+[slab(R(x0, 1, x1, 15.4), B, -2, 'frame', .3, .3) for x0, x1 in ((-4, 7), (120, 132))]
    o = plate('band', poly((-4, 16.4), (132, 16.4), (132, 28.4), (108.4, 28.4), (105.6, 24.8), (48.6, 24.8), (45.4, 28.4), (-4, 28.4)), B, 0, 'paint', .4); hole(o, R(61, 21.4, 67, 23), 1, 'dark'); P.append(bevel(o, .3))
    P += [slab(R(x0, 16.8, x1, 24, 1.6), -.3, .7, 'frame', .4, .3) for x0, x1 in ((7, 18.6), (109.4, 121))]
    for q, x in (([(-4, 29.4), (33.4, 29.4), (41, 35.4), (17.4, 62.8), (-4, 62.8)], 5), ([(132, 29.4), (114.6, 29.4), (91, 56), (96.4, 62.8), (132, 62.8)], 117.6)): o = plate('side', poly(*q), B, -.9, 'paint', .4); hole(o, R(x, 34.6, x+5.4, 36), .9, 'dark', -.9); P.append(bevel(o, .3))
    for k in range(3):
        s = 21.7*k; P.append(pl([(49.4+s, 25.8), (66.6+s, 25.8), (67.8+s, 30.4), (39.6+s, 64), (22.4+s, 64), (20.8+s, 59.6)], .6, 5, 'paint', .5, .7)); P.append(plate('pad', capsule(44+s, 45, 6, 2, -math.pi/4), .5, 1.3, 'frame', .4)); P += rivets([(x+s, y) for x, y in ((59.4, 33), (65-5, 39), (31.6, 57), (43.6, 51))], .6, .9, .4, 6)
    P.append(slab(poly((-4, 64.8), (19.4, 64.8), (21.6, 67.4), (80, 67.4), (83, 64.8), (132, 64.8), (132, 76.2), (-4, 76.2)), B, -.3, 'paint', w=.3)); P += [slab(R(x0, 69.6, x1, 77.6, .8), -1, .8, 'steel', .4, .35) for x0, x1 in ((8.2, 17.4), (110.8, 120))]; P.append(slab(R(61, 71, 67, 72.6), -.6, .1, 'dark', w=0))
    # the vent in its cradle
    P += [slab(poly((-4, 77.2), (132, 77.2), (132, 80), (104, 82.4), (24, 82.4), (-4, 80)), B, -.7, 'frame', w=.3), slab(R(53.6, 82, 74.8, 87.4, .8), -3, .3, 'steel', .4, .35), slab(poly((25, 83.4), (103, 83.4), (104, 87.6), (24, 87.6)), B, -1.9, 'frame', .2, .2)]
    P.append(pl([(29, 88), (99, 88), (107, 96.6), (107, 114), (21, 114), (21, 96.6)], -3.3, 4.4, 'paint', 0)); P += [lean(22 if k > 2 else 29-2.4*k, 88.8+3.1*k, 106 if k > 2 else 99+2.4*k, 91+3.1*k, -2.9, -2.1, 'paint', -3.6) for k in range(8)]; P += [slab(R(22.6+7.45*k, 97 if k in (0, 11) else 88.6, 24+7.45*k, 113.6), -3.5, -1.9, 'paint', .1, 0) for k in range(12)]
    for m in (0, 1):
        f = lambda x: 128-x if m else x; bx = lambda x0, y0, x1, y1, c=0: R(min(f(x0), f(x1)), y0, max(f(x0), f(x1)), y1, c)
        P += [beam((f(23.6), 80.6), (f(4), 99.6), 6, B, -1.0, 'frame', w2=.5), beam((f(17), 83.6), (f(8.4), 92), 2.6, -1.3, -.3, 'paint', w2=.4), beam((f(27.6), 87), (f(18), 96.6), 4, B, -1.7, 'frame', w2=.4), beam((f(24.6), 85.4), (f(6), 102), 1.8, -2.4, -.6, 'steel', w2=.4)]
        P += [slab(bx(17.4, 96, 21.6, 114.4), B, -1.6, 'frame', .3, .3), slab(bx(5.4, 104.6, 16, 109.6), B, -1.3, 'frame', .3, .3), slab(bx(1.6, 110.4, 16.4, 121.4, 4), B, -.7, 'paint', .9, .4), slab(bx(14, 113.4, 15.4, 117), -.9, -.5, 'dark', w=0)]; P += [slab(bx(x, 120, x+3.4, 125, .6), -3, -.2, 'steel', .3, .3) for x in (6.8, 12.2)]
    P += [slab(R(17.6, 114.6, 110.4, 117.8), B, -1.0, 'frame', .3, .3), lean(22, 118.2, 106, 122.6, -1.4, -2.4, 'paint'), slab(R(-4, 123.4, 132, 132), B, -.4, 'frame', w=.3)]; return done('enwall4', P, 128, 128)

# ---- server cabinet: two screens, a door with a warning stripe, a door with a raised cover (tecserver3)
def tecserver3():
    scale(1, 128); B = -3.4; P = [ground(128, 128, 3)]
    for x0, x1, a, b in ((-4, 24, 7, 16.4), (24.8, 63.6, 37, 51), (64.4, 132, 0, 0)):
        o = plate('top', R(x0, -4, x1, 31.6), B, -.5, 'frame'); [hole(o, R(a, 5.4+4*k, b, 6.8+4*k), 1.4, 'dark', -.5) for k in range(6) if b]; P += [bevel(o, .25), lean(x0, 32.4, x1, 40, -.5, -1.4, 'frame', B)]
    o = plate('left', R(-4, 40.8, 24, 83.6), B, -.5, 'paint'); hole(o, R(4.6, 47, 19.2, 73.4, .5), 1.8, 'frame', -.5, .4); P.append(bevel(o, .3))
    for y in (48, 60.4): frame(P, 5.6, y, 18.4, y+11, 1.4, -2.4, -.7, 'frame', .2); P.append(slab(R(7.2, y+1.6, 16.8, y+9.4), -2.4, -1.5, 'dark', .8, .2))
    P += [slab(R(x, y, x+2, y+1.8), -.7, -.2, 'dark', w=0) for x in (1.4, 20.6) for y in (51.6, 79)]
    for y in (84.4, 94): P += [slab(R(-4, y, 24, y+9), B, -1, 'frame', w=.25), lean(5, y+5, 18.8, y+8.6, -1, 0, 'frame', -1.4)]
    o = plate('left2', R(-4, 104, 24, 132), B, -.5, 'paint'); hole(o, R(5, 108.6, 18.8, 124.4, .4), 1, 'frame', -.5, .5); P.append(bevel(o, .3)); P += rivets([(x, 113) for x in (8, 16)], -1.5, .7, .3, 6)
    o = plate('door', R(24.8, 40.6, 63.6, 100.8), B, 0, 'paint'); hole(o, R(25.8, 64.8, 28.6, 76.2, .3), .9, 'dark', 0, .2); P.append(bevel(o, .3)); P += rivets([(x, y) for x in (30.4, 57.6) for y in (47.4, 93.4)], 0, 1, .3, 8); P.append(slab(R(36.8, 92, 51.4, 95.4, .3), -.2, .45, 'frame', .2, .16))
    P += [slab(R(24.8, 101.4, 63.6, 103.6), B, -1.4, 'frame', w=0)]+[slab(R(29+2.4*k, 101.4, 30.4+2.4*k, 103.6), -1.6, -.4, 'dark', .1, 0) for k in range(13)]
    o = plate('low', R(24.8, 104.4, 63.6, 125.6), B, 0, 'paint'); hole(o, R(28, 107, 60.4, 123.4, .4), 1.9, 'paint', 0, 2.2); P.append(bevel(o, .3)); o = plate('win', R(32, 111.4, 55.6, 120.4, .3), -2.2, -1.1, 'frame', .3); hole(o, R(35.6, 113, 53.6, 119), .7, 'dark', -1.1); P.append(o)
    # the wide door
    o = plate('wide', R(68, 41, 126.6, 104, .4), B, .5, 'paint', .4)
    hole(o, R(70.8, 61.6, 77.4, 83.2, .4), 1.2, 'dark', .5, .3); [hole(o, R(x, y, x+4, y+3.6), 1, 'dark', .5) for x in (71, 77) for y in (50, 87.6)]; P.append(bevel(o, .35))
    P += [slab(R(72.6, 63.6, 75.6, 81.2, .4), -.8, .2, 'frame', .3, .2)]+[slab(R(64.4, y, 68.8, y+4, .3), -2, .8, 'frame', .3, .25) for y in (49.8, 87.4)]
    P += [slab(R(85, 51, 111, 85), .4, 2.3, 'paint', 3.2, .4), slab(R(89.6, 60, 106.4, 80.6), 2.1, 2.55, 'frame', .15, .16)]; P += rivets([(x, y) for x in (91.6, 104.4) for y in (62.4, 70.4, 78.2)], 2.55, .6, .25, 6); P += rivets([(72.4, y) for y in (45.4, 96.6)], .5, 1.3, .35, 10, 'frame')
    P += [slab(R(112.4, 86.6, 116.2, 96, .3), .3, 1.1, 'frame', .2, .2), slab(R(113.2, 91.6, 115.4, 95.2), 1, 1.35, 'dark', w=0), slab(R(119, 86.4, 125, 96.4, .4), .3, 1.2, 'paint', .4, .25)]
    for x0, x1 in ((64.6, 95.4), (96.8, 126.4)): P.append(pl(box(x0, 105.4, x1, 125.4, .4), -.8, 2.4, 'frame', .35, .6))
    P += [beam(a, b, 1.2, -1, -.45, 'frame', w2=.3) for a, b in (((70, 108), (75, 112.6)), ((75, 112.6), (86, 112.6)), ((86, 112.6), (91, 108)), ((70, 122.6), (75, 118)), ((75, 118), (86, 118)), ((86, 118), (91, 122.6)))]; P += rivets([(x, y) for x in (108, 120) for y in (111, 118)], -.8, .8, .35, 6)
    P += [slab(R(100, 110, 102, 119.6, .4), -.9, -.2, 'frame', .2, .2), slab(R(-4, 126.2, 132, 132), B, -.3, 'frame', w=.25)]; return done('tecserver3', P, 128, 128)

# ---- plates over four pipes that two clamps hold (lfwall13b)
def lfwall13b():
    scale(1, 128); B = -5.2; P = [ground(128, 128, 5)]
    o = plate('top', R(.3, .4, 127.7, 33.4, .5), B, 0, 'paint', .4); [hole(o, R(x, 7.6, x+1.6, 17.8, .3), 1.2, 'dark') for x in (4.2, 122.2)]; P.append(bevel(o, .4))
    P += [slab(R(-4, 34, 132, 36.4), B, -1.8, 'dark', w=0)]
    for x0 in (3, 109.6): frame(P, x0, 27.6, x0+15.4, 31.6, .7, -.2, .4, 'frame', 0); P += [slab(R(x0+1.6+2.2*k, 28.4, x0+2.8+2.2*k, 30.8), -.2, .15, 'dark', w=0) for k in range(6)]
    o = plate('mid', R(.3, 36.8, 127.7, 66.2, .5), B, .3, 'paint', .5); [hole(o, R(x, 42.4, x+3.8, 51, .3), 1.5, 'dark', .3) for x in (30, 94)]; [hole(o, R(x0, 60.4, x1, 63.8), .8, 'dark', .3, .3) for x0, x1 in ((3.4, 8), (115.6, 124.2))]; P.append(bevel(o, .4)); P += [slab(R(x+.6, 46.8, x+3.2, 50.6), -1.2, .5, 'steel', .3, .2) for x in (30, 94)]
    P += [slab(R(-4, 66.8, 132, 71.2), B, -2.2, 'frame', w=.25), slab(R(-4, 97, 132, 99.4), B, -2.2, 'frame', w=.25)]; P += [round_beam(-4, 132, y, 2.8, -.7, 'dark', B, 7) for y in (75.2, 81.6, 88, 94.4)]
    P += [round_beam(x0, x1, y, 3.2, -.3, 'frame', B, 7) for x0, x1, y in ((54, 58, 81.6), (60, 64, 81.6), (102, 108.6, 94.4), (111, 113.6, 94.4))]+[slab(R(x, 68, x+1.6, 70), -2.4, -1.7, 'steel', .2, 0) for x in (37, 54, 73, 90, 108)]
    for x in (11.4, 24): P += [fold(x-2.4, x+2.4, [(60, .2), (62.6, 1.7), (106.4, 1.7), (110.6, 0)], 'frame', -3)]+[round_beam(x-3.8, x+3.8, y, 3.2, -.35, 'steel', B, 7) for y in (75.2, 81.6, 88, 94.4)]; P += rivets([(x, y) for y in (67.4, 103)], 1.7, 1.2, .6, 6)
    P.append(slab(R(.3, 99.8, 127.7, 127, .5), B, 0, 'paint', .4, .4)); P += [slab(R(x, 113, x+2.6, 114.2), -.2, .3, 'dark', w=0) for x in (8.6, 29.6)]; return done('lfwall13b', P, 128, 128)

# ---- engine block: six pistons over a rail, a control box below (sopanel27)
def sopanel27():
    scale(1, 128); B = -4.4; P = [ground(128, 128, 4.2), slab(R(-4, -4, 132, 64), B, -2.4, 'frame', w=0)]; X6 = (12.4, 28, 43.8, 84.2, 100, 115.6)
    o = plate('head', R(4.8, 4.4, 123.2, 57.8, 2.4), B, .2, 'paint', 1.2); hole(o, R(51, 7.4, 77.4, 10.2, .4), 1.6, 'dark', .2)
    for x in X6: hole(o, capsule(x, 44, 24, 4.4, math.pi/2), 2.2, 'frame', .2, .3)
    P.append(bevel(o, .4)); P += rivets([(x, 18.4) for x in (21, 107)], .2, 2.7, .5, 14, 'frame'); P += rivets([(x, 18.4) for x in (21, 107)], .6, 1.6, .25, 10, 'dark'); P += rivets([(x, y) for x, y in ((13, 11), (115, 11), (47.4, 13), (80.6, 13), (52.4, 28), (75.6, 28))], .2, 1.4, .4, 8)
    P += [plate('slot', capsule(x, 19.4, 5, .8, math.pi/2), .1, .4, 'dark') for x in (10.6, 117.4)]
    for x in X6: P += [cyl('piston', (-1.6, *p2(x, 34)), Z, 2.6, -24, 10, 'steel'), slab(poly((x-5, 56), (x+5, 56), (x+5, 60), (x+2.6, 63.8), (x-2.6, 63.8), (x-5, 60)), B, -.1, 'frame', .4, .35), cyl('boss', (-.2, *p2(x, 58.8)), X, 3, 1.1, 12, 'frame', 2.6)]; P += rivets([(x, 58.8)], .9, 1.2, .5, 6)
    P.append(slab(R(54.4, 28.4, 73.6, 63.6, 3.4), B, .9, 'frame', .5, .4)); P += rivets([(x, y) for x in (58.4, 69.6) for y in (33.4, 52.4, 58.4)], .9, 1.2, .4, 8); P.append(slab(R(60, 43.4, 68, 46), .8, 1.1, 'paint', w=0))
    P += [slab(R(x0, 57.6, x1, 62.6), B, -1, 'paint', .3, .3) for x0, x1 in zip((5, 18.4, 34, 49.8, 74.6, 90, 106, 121.4), (6.6, 22, 38, 53, 78.4, 94.4, 109.6, 123))]
    P += [slab(R(-4, 64.6, 132, 67.6), B, -1.4, 'frame', w=.3)]+[fold(x0, x1, [(68.2, -1.4), (71, -.3), (75.6, -.3), (77, -1.2)], 'frame', B) for x0, x1 in ((1.6, 63.2), (64.8, 126.4))]+[slab(R(x0, 70.6, x1, 73.4, .3), -.5, .15, 'paint', .2, .2) for x0, x1 in ((51, 62), (66, 77), (13, 19.6), (108.4, 115))]
    P += [slab(R(-4, 77.6, 132, 86), B, -2.4, 'frame', w=0)]+[slab(R(x0, 78.6, x1, 84.6, .8), -2.8, f, 'paint', .4, .3) for x0, x1, f in ((25.4, 44.4, -1), (80.6, 99.6, -1), (11, 23, -1.6), (105, 117, -1.6), (47.6, 60, -1.6), (68, 78, -1.6), (2, 8, -1.2), (120, 126, -1.2))]
    # control box
    o = plate('box', R(5, 87.4, 122.8, 120.4, 2.4), B, 0, 'paint', .9); hole(o, poly((25, 98.4), (103, 98.4), (103, 112.6), (100, 113.6), (28, 113.6), (25, 112.6)), .9, 'frame', 0, .3); P.append(bevel(o, .4)); P += rivets([(x, 91.8) for x in (25, 103)], 0, 1.9, .4, 10, 'frame')
    for x0 in (28.4, 72.4): P += [slab(R(x0+7.05*k, 100.6, x0+4.6+7.05*k, 110, 1), -1.1, .5, 'steel', .4, .3) for k in range(4)]; P.append(slab(R(x0+8, 112, x0+26, 115.4, .4), -.4, .7, 'frame', .3, .25))
    P += [slab(R(x0, 86.8, x1, 89.4, .3), -.6, .4, 'frame', .2, .2) for x0, x1 in ((33.4, 50), (77.4, 94))]+[slab(R(x0, 95.6, x1, 97.8, .3), -.4, .5, 'frame', .2, .2) for x0, x1 in ((30, 57.6), (69.6, 97.4))]
    for m in (0, 1):
        f = lambda x: 128-x if m else x; P += [cyl('elbow', (-.2, *p2(f(15), 95.6)), X, 4.6, 1.3, 14, 'frame', 4), tube([(f(15), 97), (f(12.6), 108), (f(16), 116.6), (f(30), 117)], 1.9, 1.0, 'frame', 8, 6), slab(R(min(f(28), f(39)), 114.6, max(f(28), f(39)), 119.6, .8), -.3, 1.6, 'paint', .4, .3), slab(R(min(f(21.4), f(23.8)), 112.4, max(f(21.4), f(23.8)), 119, .4), -.3, 1.6, 'steel', .3, .2)]
    P += [slab(R(-4, 121.2, 132, 132), B, -1.4, 'frame', w=.3)]+[slab(R(x0+4.8*k, y, x0+2.8+4.8*k, y+.8), -1.6, -1.15, 'dark', w=0) for x0 in (15, 77) for k in range(8) for y in (122.8, 124.8)]; return done('sopanel27', P, 128, 128)

# ---- the smaller engine block with a striped edge (sopanel28a)
def sopanel28a():
    scale(2, 64); B = -3.4; P = [ground(128, 64, 3.2), slab(R(-6, -6, 262, 82), B, -1.8, 'frame', w=0)]; X6 = (23, 65, 108, 147, 190, 232)
    P += [lean(8, .6, 247, 13, -1.3, -.1, 'paint', B), slab(R(118, -4, 136, 11, 3), -1.8, .3, 'frame', .3, .25)]; o = plate('head', R(8, 14.4, 247, 78.6, 1), B, 0, 'paint', .8)
    for x in X6: hole(o, capsule(x, 53, 22, 5.6, math.pi/2), 1.5, 'frame', 0, .2)
    for x in (19, 236): hole(o, R(x-1.6, 20, x+1.6, 32, 1), .8, 'dark')
    P.append(bevel(o, .3)); P += rivets([(x, 24.6) for x in (45, 210)], 0, 1, .3, 10, 'frame'); P += [slab(R(x-1, 19.6, x+1, 24.4), -.1, .2, 'steel', w=0) for x in (36, 56, 76, 96, 116, 139, 159, 179, 199, 219)]
    for x in X6: P += [cyl('piston', (-1.3, *p2(x, 42)), Z, 1.8, -12, 8, 'steel'), slab(poly((x-9, 60), (x+9, 60), (x+9.6, 69), (x+5, 75.4), (x-5, 75.4), (x-9.6, 69)), -1.5, .35, 'frame', .3, .25), cyl('boss', (.2, *p2(x, 67.4)), X, 2.2, .7, 12, 'frame', 1.9)]; P += rivets([(x, 67.4)], .9, .9, .35, 6)
    P += [slab(R(28, 81, 228, 93), B, -1.4, 'frame', w=.2), slab(poly((92, 83), (166, 83), (186, 94), (70, 94)), -1.7, -.7, 'paint', .3, .25), slab(R(113, 87, 126, 93), -.9, -.2, 'frame', .2, .2), slab(R(130, 87, 143, 93), -.9, -.2, 'frame', .2, .2), slab(R(-6, 82, 24, 100), B, -1.1, 'frame', w=.2), slab(R(232, 82, 262, 100), B, -1.1, 'frame', w=.2), slab(R(28, 94.6, 228, 101), B, -1.7, 'frame', w=.2)]
    P += [slab(R(x, 95.6, x+15, 100.4, .5), -1.9, -.5, 'steel', .2, .2) for x in (40, 201)]; o = plate('sill', R(3, 102, 253, 126, 1), B, -.2, 'paint', .4); hole(o, R(9, 105, 45, 122.6, .6), .8, 'dark', -.2, .2); P.append(bevel(o, .3))
    P += [slab(R(20, 107, 43, 120.6, .5), -1, -.35, 'frame', .2, .2), cyl('lock', (-1, *p2(14, 110)), X, 1.6, .7, 10, 'steel', 1.4)]+[slab(R(x-4, y-1.4, x+4, y+1.4, 1), -.3, .15, 'frame', .15, .14) for x in (221, 233, 245) for y in (107, 121)]; return done('sopanel28a', P, 128, 64)

# ---- plain wall plates between two rails (stewall4)
def stewall4():
    scale(1, 128); B = -2.8; P = [ground(64, 128, 2.4)]; o = plate('up', R(8.2, .3, 55.8, 63, .4), B, 0, 'paint', .3)
    hole(o, R(28, 1.4, 36, 2.8, .3), .8, 'dark'); [hole(o, capsule(x, 55, 5, .8, 0), .7, 'dark') for x in (16.4, 47.4)]; [hole(o, capsule(x, 7, 4, .7, a), .7, 'dark') for x, a in ((17, math.pi/4), (47.4, -math.pi/4))]; P.append(bevel(o, .3)); P += rivets([(23.6, 1.9), (40.6, 1.9), (22.6, 13.6), (41.6, 13.6), (32, 55)], 0, 1, .35, 10)
    P.append(slab(R(8.2, 63.4, 55.8, 67), B, -1.4, 'frame', w=.2)); o = plate('low', poly((8.2, 75), (55.8, 75), (55.8, 116), (49.4, 116), (49.4, 118.6), (43.4, 118.6), (43.4, 111.8), (20.8, 111.8), (20.8, 118.6), (14.6, 118.6), (14.6, 116), (8.2, 116)), B, 0, 'paint', .3)
    hole(o, capsule(32, 93, 8, .9, 0), .9, 'dark'); P += [bevel(o, .3), lean(8.2, 67.2, 55.8, 75.2, -1.1, 0, 'paint', B)]; P += [plate('lug', capsule(x, 76, 4.4, .8, math.pi/2), -.2, .4, 'frame', .2) for x in (18.4, 45.6)]; P += rivets([(23.4, 107.4), (40.4, 107.4)], 0, 1, .35, 10)
    P += [slab(R(21.4, 112.4, 42.8, 118.4, .4), B, -.6, 'frame', .3, .3), slab(R(14.8, 119.4, 49.2, 132), B, -1, 'frame', w=.25)]+[slab(R(x0, 116.8, x1, 126, .4), B, -.2, 'frame', .3, .3) for x0, x1 in ((8.4, 14), (50, 55.6))]
    for x0, x1, a, b in ((-4, 7.4, -4, 1.4), (56.6, 68, 62.6, 68)):
        P += [slab(R(x0, -4, x1, 132), B, -.9, 'frame', w=.25)]+[slab(R(a, y, b, y+31.4), -1.2, -.2, 'dark', .2, .2) for y in (21, 74.6)]; c = 4.6 if a < 0 else 59.4
        P += [slab(R(c-1.6, y, c+1.6, y+h, .3), -1.1, f, 'frame', .2, .2) for y, h, f in ((58.6, 4, -.3), (63.2, 4, -.1), (110.4, 11.6, -.3), (-.4, 3.4, -.4))]
    P += [slab(R(x0, y, x0+1.4, y+9.6), -1.6, .35, 'frame', .15, .16) for x0 in (7.6, 55) for y in (43.4, 97.4)]; return done('stewall4', P, 64, 128)

# ---- EnPro's column with a ladder of slats (enwall3)
def enwall3():
    scale(.5, 256); B = -3.6; P = [ground(32, 256, 3.4)]
    P += [slab(R(x0, -2, x1, 130), B, f, 'paint', .15, .25) for x0, x1, f in ((-2, .9, 0), (1.2, 2.4, -.9), (13.6, 14.8, -.9), (15.1, 18, 0))]
    o = plate('body', poly((2.7, 1.6), (13.3, 1.6), (13.3, 50), (11.6, 51), (11.6, 61.4), (13.3, 62.4), (13.3, 93), (12.2, 95), (12.2, 114), (3.8, 114), (3.8, 95), (2.7, 93), (2.7, 62.4), (4.4, 61.4), (4.4, 51), (2.7, 50)), B, -.1, 'paint', .4)
    hole(o, R(6.5, 33.4, 9.5, 110.8), 2.6, 'dark', -.1, .15); hole(o, R(4.9, 51.8, 11.1, 60.8), 2.6, 'dark', -.1); [hole(o, R(*r), .8, 'dark', -.1) for r in ((5.4, 8.2, 6.6, 9.6), (9.4, 8.2, 10.6, 9.6), (3.4, 2.4, 4.4, 4), (11.6, 2.4, 12.6, 4), (7.4, 22.2, 8.6, 25.2))]; P.append(bevel(o, .25))
    P += [lean(6.4, 33.9+1.5*k, 9.6, 34.8+1.5*k, -1.7, -.7, 'steel', -2.2) for k in range(51) if not 51.4 < 34+1.5*k < 60.6]+[lean(x, 52.2+1.5*k, x+1.7, 53.1+1.5*k, -1.7, -.7, 'steel', -2.2) for k in range(6) for x in (5.1, 7.15, 9.2)]
    P += [slab(R(x, y, x+1.8, y+1.9, .2), -1.1, .7, 'steel', .25, .25) for x in (.7, 13.5) for y in (49.6, 60.8)]+[slab(R(x, 62.8, x+2, 67, .8), -.3, .6, 'steel', .25, .25) for x in (3.3, 10.7)]+[slab(R(x, 94.6, x+1.4, 103), -1, .5, 'steel', .25, .25) for x in (2.7, 11.9)]+[slab(R(x, 89, x+.5, 92), -.3, .1, 'dark', w=0) for x in (3.4, 12.1)]
    P += [slab(R(2.7, 114.6, 13.3, 116.8), B, -1, 'frame', .2, .2), slab(R(2.2, 117.2, 13.8, 119.4), B, .3, 'frame', .3, .3), slab(R(2.7, 119.8, 13.3, 130), B, -.4, 'frame', w=.25), slab(R(5.2, 121.6, 10.8, 125, .2), -.6, 0, 'steel', .15, .16), slab(R(2.7, -2, 13.3, 1.2), B, .3, 'frame', w=.25)]; return done('enwall3', P, 32, 256)

# ---- cast girders with sunken fields, two abreast and one (girders02e, girders02d)
def fields(name, n):
    scale(.5, 256); w = 64*n; P = [ground(w, 256, 3.4)]; o = plate('web', R(-3, -3, 32*n+3, 131), -3.8, 0, 'paint')
    for k in range(n):
        for y0, y1 in ((18.4, 28.2), (33.4, 43.4), (48.6, 112.6)): hole(o, R(3.2+32*k, y0, 28.8+32*k, y1, .5), 2.3, 'paint', 0, .7)
    P.append(bevel(o, .45)); P += [slab(R(-3, y-.9, 32*n+3, y+.9), -.3, .7, 'paint', .25, .3) for y in (14.8, 45.9)]
    for k in range(n): P += rivets([(x+32*k, y) for x in (4.6, 11.9, 19.9, 27.2) for y in (5, 116.4, 123.6)]+[(x+32*k, 30.8) for x in (6, 16, 26)], 0, 1.7, .8, 8, 'frame'); P += rivets([(1+32*k, 53+11*j) for j in range(6)], 0, 1.4, .7, 8, 'frame'); P += [slab(R(14.6+32*k, 48.8, 17.4+32*k, 112.4), -2.6, -1.2, 'paint', .4, .3)]
    return done(name, P, w, 256)
def girders02e(): return fields('girders02e', 2)
def girders02d(): return fields('girders02d', 1)

# ---- factory wall: plates between ribs over a heavy sill (outfactory1)
def outfactory1():
    scale(2, 64); B = -3; P = [ground(64, 64, 2.8), fold(-4, 132, [(-4, -1.2), (12.6, -1)], 'paint', B), fold(-4, 132, [(13, -.4), (15, .1), (23, .1), (25, -.4)], 'frame', B), slab(R(-4, 25.4, 132, 28), B, -1.3, 'dark', w=0), slab(R(-4, 28.2, 132, 31), B, -.5, 'frame', w=.2)]
    for x0, x1 in ((-20, 15), (17, 47), (49, 79), (81, 111), (113, 148)): P.append(fold(max(x0, -4), min(x1, 132), [(31.6, -1.5), (48, -.9), (95.4, -.9)], 'paint', B))
    for x in (16, 48, 80, 112): P += [cyl('rod', (-1.0, *p2(x, 94)), Z, .55, 58/S_(), 8, 'frame')]+[slab(R(x-4.4, y, x+4.4, y+4.4, .6), -1.1, -.1, 'frame', .2, .2) for y in (50, 85)]; P += rivets([(x+d, y) for d in (-3, 3) for y in (52.2, 87.2)], -.1, .45, .25, 6)
    P += [fold(-4, 132, [(96.4, -1), (98.6, .5), (108, .3), (112.6, -.6)], 'frame', B), slab(R(-4, 113.4, 32, 132), B, -.9, 'paint', w=.2), slab(R(97, 113.4, 132, 132), B, -.9, 'paint', w=.2), slab(R(37, 115.4, 92, 132, 2), B, -1, 'paint', .4, .3)]
    P += [slab(poly((31, 111), (47, 111), (47, 116), (39, 118), (37, 132), (31, 132)), B, .5, 'frame', .3, .25), slab(poly((97, 111), (81, 111), (81, 116), (89, 118), (91, 132), (97, 132)), B, .5, 'frame', .3, .25)]+[slab(R(x, 95, x+8, 107, .8), -.4, 1.1, 'frame', .3, .25) for x in (12, 108)]
    P += rivets([(x, y) for x, y in ((5, 118), (12, 118), (8.6, 123), (17, 123), (110, 118), (117, 118), (113, 123), (122, 123))], -.9, .8, .4, 6); return done('outfactory1', P, 64, 64)
def S_():
    import walls
    return walls.S

# ---- four plates in a cross of rails, one with a six sided cap (mcityc30)
def mcityc30():
    scale(1, 128); B = -2.6; P = [ground(128, 128, 2.2)]
    P += [slab(R(*r), B, -.3, 'frame', w=.3) for r in ((-4, 61.2, 132, 66.2), (61.2, -4, 66.2, 60.8), (61.2, 66.6, 66.2, 132), (-4, -4, 132, 2.4), (-4, 125.4, 132, 132), (-4, 2.8, 2.4, 60.8), (-4, 66.6, 2.4, 125), (125.4, 2.8, 132, 60.8), (125.4, 66.6, 132, 125))]
    for x0 in (3.4, 67.2):
        for y0 in (3.4, 67.2): P.append(slab(R(x0, y0, x0+57, y0+57, .4), B, -.1, 'paint', .4, .4)); P += rivets([(x0+x, y0+y) for x in (4, 53) for y in (4.4, 52.6)], -.1, .9, .35, 6)
    P += [slab(R(13, 5.8, 31, 9.8, .3), -.2, .5, 'frame', .25, .2), slab(R(32.6, 5.8, 50, 9.8, .3), -.2, .5, 'frame', .25, .2)]; h = lambda r: [(95.6+r*math.sin(k*math.pi/3), 96.6-r*math.cos(k*math.pi/3)) for k in range(6)][::-1]
    P += [slab(poly(*h(15.4)), -.2, 1.1, 'frame', 2.2, .35), slab(poly(*h(9)), 1, 1.5, 'frame', .3, .25)]; P += rivets([(95.6, 89.4)], 1.5, 1.1, .4, 10); P.append(slab(R(95, 98.6, 96.2, 104), 1.4, 1.75, 'dark', w=0))
    P += [slab(R(62.2, y, 65.2, y+2, .2), -.4, .2, 'frame', .2, .16) for y in (3.6, 57, 68, 122)]+[slab(R(x, 62.4, x+2, 65, .2), -.4, .2, 'frame', .2, .16) for x in (4, 57, 69, 121)]; return done('mcityc30', P, 128, 128)

# ---- small plate with sloped rim and bolts (stelabwafer2)
def wafer2():
    scale(4, 32); P = [ground(64, 32, 1.4), slab(R(-1, -1, 257, 129), -1.8, -.9, 'frame', w=0)]; o = plate('plate', R(1.6, 1.6, 254.4, 126.4), -1.6, 0, 'paint', 1.8)
    for x in (33, 194): hole(o, R(x, 113.4, x+30, 119.6), .6, 'dark', -.1)
    P.append(bevel(o, .25)); P += rivets([(x, y) for x in (38, 60, 196, 218) for y in (27, 47, 69, 91)], 0, .72, .4, 8); return done('wafer2', P, 64, 32)

# ---- wide bent plate with six bolts (lfwall3a)
def lfwall3a():
    scale(1, 128); P = [ground(128, 128, 1.6)]
    for y0, y1 in ((-4, 63.8), (64.2, 132)):
        a, b = p2(0, y1), p2(0, y0); ys = ((.3, -1.3), (11, 0), (117, 0), (127.7, -1.3)); r = [[(x, p2(px, 0)[0], z) for px, x in ys]+[(-2.4, p2(127.7, 0)[0], z), (-2.4, p2(.3, 0)[0], z)] for z in (a[1], b[1])]; import kit; P.append(bevel(kit.loft('sheet', r, 'paint'), .25))
    P += rivets([(x, y) for x in (38, 89.4) for y in (32, 63.99, 95.6)], 0, 1.8, .7, 12); P += rivets([(x, y) for x in (5.6, 122.4) for y in (16, 48, 80, 112)], -.75, 1, .5, 6); return done('lfwall3a', P, 128, 128)

# ---- wire mesh in a frame. One can look through it, so it has no ground and stays less than 1 deep (sopanel32)
def sopanel32():
    scale(2, 64); x0, x1 = -.62, -.28; import kit; bm = bmesh.new(); w, h, t = 14.8, 11.6, .84
    for i in range(24):
        for j in range(-1, 13):
            cx, cy = 2+i*w*.75+4, j*h+(h/2 if i % 2 else 0)
            if not (4 < cx < 252 and 0 < cy < 128) or abs(cx-128) < 3 : continue
            H = [(-w/2, 0), (-w/4, -h/2), (w/4, -h/2), (w/2, 0), (w/4, h/2), (-w/4, h/2)]; ring = lambda s, x: [bm.verts.new((x, *p2(cx+a*s, cy+b*s))) for a, b in H]
            of, nf, ob, nb = ring(1, x1), ring(t, x1), ring(1, x0), ring(t, x0)
            for k in range(6): m = (k+1) % 6; bm.faces.new((of[k], of[m], nf[m], nf[k])); bm.faces.new((ob[m], ob[k], nb[k], nb[m])); bm.faces.new((nf[k], nf[m], nb[m], nb[k]))
    for f in bm.faces:
        f.normal_update()
    # the order of the corners decides which way a face looks: front +x, back -x, the holes' sides inwards
    fl = []
    for f in bm.faces:
        X_ = [v.co.x for v in f.verts]; c = f.calc_center_median()
        if max(X_)-min(X_) < 1e-4 and (f.normal.x > 0) != (X_[0] > (x0+x1)/2): fl.append(f)
    bmesh.ops.reverse_faces(bm, faces=fl); me = bpy.data.meshes.new('mesh'); bm.to_mesh(me); bm.free()
    for n in kit.MATS: me.materials.append(bpy.data.materials[n])
    for p in me.polygons: p.material_index = 0
    P = [kit.link(bpy.data.objects.new('mesh', me))]; a = -.95
    P += [slab(R(*r), a, f, 'frame', .15, .2) for r, f in (((-6, -6, 262, 5), .2), ((-6, 123, 262, 134), .2), ((-6, 5, 8, 123), .2), ((248, 5, 262, 123), .2), ((122, 5, 134, 123), .35), ((9, 56.6, 121, 70), .35), ((135, 56.6, 247, 70), .35))]
    P += [slab(R(*r, 1), a-.02, .6, 'frame', .15, .2) for r in ((-6, -6, 11, 39), (245, -6, 262, 39), (-6, 88, 11, 134), (245, 88, 262, 134))]+[slab(R(121, 56, 135, 71, 2), a-.02, .9, 'frame', .2, .2)]
    P += [slab(R(x, 59.6, x+9, 67), .3, .6, 'steel', .1, .14) for x in (94, 154)]+[slab(R(x, y, x+4.6, y+9.6), .3, .6, 'steel', .1, .14) for x in (125.6,) for y in (29, 90)]+[slab(R(x, 61.4, x+12, 65), .3, .75, 'frame', .15, .14) for x in (58, 184)]; P += rivets([(x, y) for x in (4.4, 251.6) for y in (6, 35, 92, 122)], .6, .5, .22, 8)
    return done('sopanel32', P, 128, 64)

# ---- plate with two handholds over a pale stepped foot (enwall8a4)
def enwall8a4():
    scale(1, 128); B = -3.4; P = [ground(64, 128, 3.2), slab(R(-4, -4, 68, 10.4), B, 0, 'paint', w=.25)]
    o = plate('up', poly((.2, 11.6), (63.8, 11.6), (63.8, 41), (54, 41), (54, 42.4), (10, 42.4), (10, 41), (.2, 41)), B, 0, 'paint', .35)
    for y in (18.8, 34.4): hole(o, R(27.8, y, 36.4, y+4.8, 1), 2.2, 'dark')
    P.append(bevel(o, .3)); P += [cyl('bar', (-.7, p2(28, y)[0], p2(0, y)[1]), Y, .5, 8.4, 8, 'steel') for y in (20.2, 35.8)]
    o = plate('main', poly((.2, 43), (9, 43), (10.4, 44.2), (53.6, 44.2), (55, 43), (63.8, 43), (63.8, 86), (.2, 86)), B, .1, 'paint', .4); hole(o, R(25, 50, 39.4, 52.2, .3), 1.4, 'dark', .1); P.append(bevel(o, .3))
    P += [slab(R(x0, 53, x1, 61.4, .6), -1, .6, 'frame', .3, .25) for x0, x1 in ((-1, 2), (62, 65))]; P += rivets([(x, y) for x in (4, 60) for y in (21, 45.8, 70)], 0, 1, .4, 8)
    o = plate('step', R(.2, 86.6, 63.8, 96.4), B, .5, 'paint', .4); [hole(o, R(x0, 93.6, x1, 94.8), .9, 'dark', .5) for x0, x1 in ((4, 15.4), (49, 60.4))]; P.append(bevel(o, .3))
    P += [slab(R(-4, 97, 68, 105.4), B, -1.4, 'frame', w=.25), lean(.2, 105.9, 63.8, 113.6, .3, .6, 'paint', B), slab(R(.2, 114.2, 63.8, 132), B, .1, 'paint', .3, .3)]; P += [slab(R(x-.6, 118.4, x+.6, 123.8, .3), -.2, .7, 'steel', .15, .16) for x in (6.6, 57.6)]
    return done('enwall8a4', P, 64, 128)
