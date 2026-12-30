# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the fifteenth batch: honeycomb plates, a wall with a spiral valve, the reactor's great clamps, a rusty gate, two cave
panels and a strip light. Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule, lean
from base6 import rivets
from base12 import regular
from base13 import pp, mirror, thin
from walls import scale, tube

def hexa(x, r, y0, y1, k): return [(x, y0), (x+r, y0+k), (x+r, y1-k), (x, y1), (x-r, y1-k), (x-r, y0+k)]   # tall six sided plate

# ---- three rows of six sided plates over a split foot, 192 x 384 (lfwall32). Drawn 64 x 128, radii are world units
def lfwall32():
    scale(1/3, 384); B = -8; P = [plate('ground', rect(-9, -9, 201, 393), -12, -6, 'dark')]
    for xs, y0, y1, h in (((0, 16, 32, 48, 64), 7.4, 61.6, 0), ((8, 24, 40, 56), 61.4, 88.8, 0), ((0, 16, 32, 48, 64), 88.6, 101.4, .8)):
        for x in xs: P += [pp(B, hexa(x, 7.3, y0+.5, y1-.5, 3.9), -2.6, 'frame', 1.6, .6), pp(B, hexa(x, 6.1, y0+1.9, y1-1.9, 3.3), h, 'paint', 1.8, .7)]
    P += [pp(B, ((-1, -1), (65, -1), (65, 5), (64, 5), (56, 7.6), (48, 3.2), (40, 7.6), (32, 3.2), (24, 7.6), (16, 3.2), (8, 7.6), (0, 3.2), (-1, 3.6)), -1.2, 'paint', 1.0, .5)]
    foot = [(-1, 101.6), (0, 101.6), (8, 105.4), (14.4, 102.6), (14.4, 115), (8.8, 115.8), (8.8, 122.6), (-1, 122.6)]; mid = [(16, 102.2), (24, 105.6), (31.3, 102.2), (31.3, 122.6), (10, 122.6), (10, 117), (16, 116)]
    P += [pp(B, q, .4, 'paint', 1.4, .6) for q in (foot, mirror(foot, 64))]+[pp(B, q, 1.4, 'paint', 1.8, .6) for q in (mid, mirror(mid, 64))]
    P += [fold(-1, 65, [(123.4, -1.4), (124.6, 1.2), (126, 1.2), (126.8, -1), (129, -1)], 'frame', B), pp(B, ((22, 123), (42, 123), (45, 126.6), (45, 129), (19, 129), (19, 126.6)), 3, 'frame', 1.6, .6)]
    P += [cyl('disc', (1.2, *p2(39, 114.4)), X, 10, 1.8, 24, 'frame', 8.4), cyl('hub', (2.6, *p2(39, 114.4)), X, 4.6, 1.2, 14, 'dark', 3.8), cyl('nut', (1.2, *p2(20.6, 108.6)), X, 5, 1.8, 6, 'frame', 4.2), cyl('port', (-.2, *p2(16, 56)), X, 5.4, 1.4, 18, 'frame', 4.4), cyl('dome', (-.2, *p2(56, 68)), X, 8, 1.6, 18, 'frame', 6.4)]
    P += [slab(R(27, 112.4, 30, 118, .3), 1.2, 2.6, 'frame', .6, .3)]+[slab(R(x+a, y, x+a+.9, y+2.6), -.3, .9, 'dark', .2, 0) for x in (0, 16, 32, 48, 64) for a in (-4.4, 3.4) for y in (16, 51.4) if 0 < x+a < 63]+[beam(a, b, .8, -.2, .9, 'dark', .1) for a, b in (((36, 65.4), (37.2, 66.8)), ((43.6, 66.8), (44.8, 65.4)), ((36, 85), (37.2, 83.4)), ((43.6, 83.4), (44.8, 85)))]
    P += rivets([(x, y) for x in (3, 61) for y in (106.4, 113.6)]+[(34, y) for y in (105.6, 112)]+[(29.6, 105.6)], 1.2, 1.7, 1, 8, 'steel'); return done('lfwall32', P, 192, 384, back=-12)

# ---- great clamps over a ledge and a sunken disc, 896 x 448 (reactortrim3). Drawn 256 x 128, radii are world units
def reactortrim3():
    scale(1/3.5, 448); B = -26; P = [plate('ground', rect(-20, -20, 916, 468), -30, -24, 'dark')]; o = plate('wall', R(-3, 1.6, 259, 90), B, 0, 'paint', 3); hole(o, regular(128, 46, 19.4, 48), 13, 'dark', 0, 7)
    for x in (16, 80, 144, 208): hole(o, R(x, 3.6, x+32, 12.6, .6), 4, 'paint', 0, 2.4)
    P += [bevel(o, 1.4), cyl('disc', (-14, *p2(128, 46)), X, 49, 5, 40, 'frame', 45), slab(R(-3, 91.6, 259, 130), B, -8, 'paint', 2, 1.2)]
    for x in (32, 96, 160, 224):
        P += [pp(B, ((x-15.6, 92.4), (x-10, 92.4), (x-10, 97.6), (x-7, 101), (x+7, 101), (x+10, 97.6), (x+10, 92.4), (x+15.6, 92.4), (x+15.6, 122), (x+13, 125), (x-13, 125), (x-15.6, 122)), 5, 'frame', 5, 1.6), slab(R(x-9, 86.4, x+9, 99.4, 2), B, 2.6, 'paint', 5, 1.6), slab(R(x-10, 105, x+10, 120, 1), 4, 7.4, 'frame', 2, 1)]
        P += [slab(R(x+23, 96.4, x+41, 103, .6), -9, -4.6, 'frame', 1.6, .8)]+rivets([(x+a, y) for a in (-12.8, 12.8) for y in (105.4, 119)], 5, 4.4, 2, 10, 'dark')
    P += [slab(R(-9, 96.4, 9, 103, .6), -9, -4.6, 'frame', 1.6, .8)]+rivets([(x, 80) for x in range(16, 256, 32)], 0, 4, 1.8, 10, 'frame'); return done('reactortrim3', P, 896, 448, back=-30)

# ---- factory pillar: two grooves, a cross piece and a band of bent ribs, 64 x 128 (outfactory13)
def outfactory13():
    scale(1, 128); B = -4; P = [ground(64, 128, 3.8), slab(R(-1, -1, 65, 2), B, .3, 'frame', .4, .25)]; t = [(-1, 3), (65, 3), (65, 13.6), (36, 13.6), (36, 8), (28, 8), (28, 13.6), (-1, 13.6)]
    o = plate('top', poly(*t), B, 0, 'paint', .4); [hole(o, R(x, 4.6, x+13, 8.6, .4), 1.1, 'dark', 0, .4) for x in (9, 41)]; P += [bevel(o, .28), slab(R(29, 9, 35, 14), B, -.8, 'frame', .3, .2)]
    P += [slab(R(x0, 15, x1, y1), B, h, 'paint', .4, .28) for x0, x1, y1, h in ((-1, 13, 63, 0), (15, 49, 36.6, 0), (51, 65, 63, 0), (15, 49, 63, 0))[:3]]+[slab(R(15, 42.4, 49, 66), B, 0, 'paint', .4, .28), slab(R(-1, 64.4, 65, 97), B, -.1, 'paint', .3, .22), slab(R(10, 38, 54, 41.6, .3), B, .9, 'frame', .5, .3), slab(R(26, 37, 38, 42.4, .3), .6, 1.3, 'frame', .3, .2)]
    P += [slab(R(x, 33, x+2.6, 37.4, .2), -.2, .6, 'frame', .2, .12) for x in (10.6, 50.8)]+[fold(-1, 65, [(98, -.2), (99, .4), (100, .4), (100.6, -1)], 'frame', B), slab(R(-1, 100, 65, 120), B, -1.9, 'dark', .1, 0), slab(R(-1, 120.4, 65, 129), B, .1, 'paint', .4, .28)]
    P += [pp(-2.4, ((x, 101), (x+2.4, 101), (x-.6, 107), (x-.6, 113), (x+2.4, 119.6), (x, 119.6), (x-3, 113), (x-3, 107)), 0, 'paint', .4, .2) for x in [2.4+4*k for k in range(17)]]
    P += [slab(R(42.4, 106, 57.6, 118.6, .5), -1.9, .5, 'frame', .4, .25), slab(R(48.8, 107.4, 51.2, 117.4), .3, .8, 'dark', .1, 0)]+rivets([(x, y) for x in (5, 59) for y in (20, 58, 70, 92)], 0, 1, .4, 8, 'frame'); return done('outfactory13', P, 64, 128)

def cavwarhaz1():   # raised warning strip in a frame, 16 x 128
    scale(1, 128); B = -2.4; return done('cavwarhaz1', [ground(16, 128, 2.2), slab(R(-1, -1, 17, 129), B, -.9, 'frame', .3, .2), slab(R(2.6, 2, 13.4, 126, 1.2), B, .3, 'paint', .7, .35)]+[slab(R(x, 63, x+1.6, 65), -1, -.3, 'frame', .15, .1) for x in (.4, 14)]+rivets([(8, 6), (8, 122)], .3, .8, .35, 8, 'steel'), 16, 128)

# ---- rusty gate: vents, a ledge with a handle, two tall leaves and a studded foot, 96 x 160 (maldoor_org02)
def maldoor():
    scale(1, 160); B = -5.4; f = lambda *q: [(x*1.5, y*1.25) for x, y in q]; Q = lambda x0, y0, x1, y1, c=0: R(x0*1.5, y0*1.25, x1*1.5, y1*1.25, c); P = [ground(96, 160, 5.2)]
    o = plate('top', Q(-1, -1, 65, 22.8), B, 0, 'paint', .5); hole(o, Q(21, 2, 44, 9), 2.4, 'rubber', 0, .6); [hole(o, Q(x, 3, x+5, 7.6), 1.2, 'rubber', 0, .4) for x in (6.6, 52.4)]; P.append(bevel(o, .32))
    P += [lean(31.6, 2.9+1.72*k, 65.8, 4.3+1.72*k, -1.7, -.1, 'paint', -2.4) for k in range(5)]+[slab(R(x*1.5+.4, 4.4+1.7*k, x*1.5+7, 5.2+1.7*k), -1.2, -.2, 'paint', .1, 0) for x in (6.6, 52.4) for k in range(3)]
    P += [pp(-.2, f((22.6, 17.6), (26, 15.4), (38.6, 15.4), (42, 17.6), (42, 18.8), (22.6, 18.8)), 1.0, 'paint', .4, .28), slab(Q(27, 16.2, 37.4, 17.8), .8, 1.3, 'frame', .15, .1), slab(Q(24.6, 19.4, 40, 20.6), -.1, .4, 'frame', .15, .1)]
    ledge = plate('ledge', Q(-1, 23.8, 65, 33.6), B, 1.2, 'paint', 1.2); hole(ledge, poly(*f((13, 25), (50, 25), (52.6, 27), (49.4, 31), (15, 31), (11.6, 27))), 3.4, 'dark', 1.2, 1.2); P += [bevel(ledge, .4), slab(Q(17, 27.4, 47, 29.4, .4), -2.6, .3, 'paint', .5, .3)]
    P += [slab(Q(-1, 34.4, 65, 38.4), B, -1.4, 'frame', .4, .25)]+[slab(Q(x0, 34.8, x1, 38), -1.6, .4, 'paint', .4, .25) for x0, x1 in ((0, 17), (47, 64))]+[slab(Q(x, 35.6, x+3.6, 37.2), .2, .8, 'dark', .15, .1) for x in (3, 9.6, 50.6, 57.2)]
    for x0, x1 in ((3, 27.6), (36.4, 61)): P.append(pp(B, f((x0, 39.4), (x1, 39.4), (x1, 94), (x1-2, 91), (x0+2.6 if x0 < 30 else x0+2, 91), (x0, 94)), .9, 'paint', 1.0, .4))
    P += [slab(Q(-1, 39.4, 65, 92), B, -.9, 'paint', .4, .28), pp(B, f((-1, 95), (3, 95), (6, 92.6), (25, 92.6), (28, 95.6), (36, 95.6), (39, 92.6), (58, 92.6), (61, 95), (65, 95), (65, 117.4), (-1, 117.4)), 1.4, 'paint', 1.0, .4)]
    P += rivets(f(*[(s+a, y) for y, r in ((108, (0, 4, 8, 11.6)), (111.6, (4, 8)), (115.4, (0, 4, 8, 11.6))) for a in r for s in (9.6, 43)]), 1.4, 1.3, .5, 8, 'dark')+[slab(Q(x, y, x+5, y+1.2), 1.2, 1.8, 'dark', .1, 0) for x in (3, 56) for y in (106.4, 114.8)]
    P += [slab(Q(28, 106.8, 36, 108.6, .3), 1.2, 2.2, 'frame', .3, .2)]+[slab(Q(x, 110.4+1.4*k, x+2.4, 111+1.4*k), 1.3, 1.75, 'dark', .05, 0) for x in (28.4, 33.2) for k in range(4)]
    P += [fold(-1.5, 97.5, [(147.6, -.4), (149, .6), (152, .8), (154, .2), (155, -1.4)], 'frame', B), slab(Q(-1, 124.4, 65, 129), B, -1.4, 'paint', .4, .25), slab(Q(24.6, 118, 39.6, 127.6, .8), B, 1.8, 'frame', 1.0, .4)]+[slab(Q(x, 118.6, x+7.4, 126, .6), B, 1.5, 'frame', .7, .35) for x in (9.6, 47)]+[slab(Q(x, 123.6, x+4, 127.4, .4), B, .4, 'frame', .4, .25) for x in (4.4, 55.6)]; return done('maldoor', P, 96, 160)

# ---- spiral valve among plates, a window, keyholes and an instrument, 128 x 128 (sopanel28)
def sopanel28():
    scale(1, 128); B = -6; P = [ground(128, 128, 5.8)]; ring = lambda x, y, r0, r1, a, b, n: [(x+r0*math.cos(a+(b-a)*k/n), y+r0*math.sin(a+(b-a)*k/n)) for k in range(n+1)]+[(x+r1*math.cos(b+(a-b)*k/n), y+r1*math.sin(b+(a-b)*k/n)) for k in range(n+1)]
    P += [slab(R(-1, -1, 129, 8.6), B, 0, 'paint', .5, .3), fold(-1, 129, [(9.6, -1.8), (16, -3.4)], 'frame', B), cyl('eye', (-2.4, *p2(18.6, 13)), X, 3.4, 1.8, 14, 'frame', 2.8)]+rivets([(x, y) for x in (18.6, 38.6, 58.6, 78.6, 98.6) for y in (1.8,)]+[(x, 6.6) for x in (58.6, 78.6, 98.6)], 0, .6, .25, 6, 'steel')
    o = plate('left', poly((-1, 23), (38, 23), (38, 50.6), (19, 50.6), (19, 93), (33, 93), (33, 99.6), (12, 99.6), (12, 115), (-1, 115)), B, 0, 'paint', .5); hole(o, capsule(27.6, 31, 11, 4.4, 2.05), 2.2, 'dark', 0, .8); [hole(o, regular(x, y, r, 12), .9, 'dark', 0, .2) for x, y, r in ((30, 46.6, 1.8), (18.4, 48, .9), (14.8, 27.2, .8), (20, 27.2, .8))]
    hole(o, R(14.6, 61, 16, 84.6, .3), .9, 'dark', 0, .1); P += [bevel(o, .3), cyl('piston', (-2, *p2(32, 26.4)), X, 4, 2.8, 20, 'frame', 3.4)]+[slab(R(x, y, x+2.4, y+3), -.1, .3, 'steel', .08, 0) for x, y in ((3, 26), (3, 110))]+[slab(R(2.4, y, 3.4, y+7.4), -.1, .25, 'dark', .05, 0) for y in (35, 55, 75, 95)]
    q = [(38.6, 16.6), (63, 16.6), (64.4, 18), (65.4, 61.6), (49, 61.6), (45.6, 58), (45.6, 51), (41.4, 48), (41.4, 27), (38.6, 24)]; o = plate('mid', poly(*q), B, .6, 'paint', .7); hole(o, R(44, 18.8, 58.4, 24.4, .4), .9, 'frame', .6, .3); hole(o, regular(59.6, 54.2, 1.9, 12), 1, 'dark', .6, .2); P += [bevel(o, .32), cyl('eye', (.5, *p2(42.8, 44.8)), X, 2.1, .6, 12, 'frame', 1.6), slab(R(43.6, 34, 45, 39.6, .4), .5, .95, 'dark', .1, 0)]
    P += [slab(R(66.4, 17, 67.8, 60), B, -1.6, 'frame', .3, .15), slab(R(69.4, 17.4, 129, 23.6), B, .5, 'paint', .4, .28)]; o = plate('right', R(69.4, 24.6, 129, 56.6), B, 0, 'paint', .6)
    for x in (77.4, 98.6, 120): hole(o, poly((x-2.4, 39.6), (x-1.2, 37.4), (x+1.2, 37.4), (x+2.4, 39.6), (x+2.4, 45.6), (x+4.6, 47.4), (x+4.6, 51.6), (x+2, 54), (x-2, 54), (x-4.6, 51.6), (x-4.6, 47.4), (x-2.4, 45.6)), 2.2, 'dark', 0, .4); P.append(cyl('key', (-2.1, *p2(x, 51)), X, 2, 1.9, 12, 'frame', 1.5))
    P += [bevel(o, .3), slab(R(75, 27, 76.4, 32.6, .4), -.1, .3, 'dark', .08, 0)]+[slab(R(x, 27, x+1, 30.6), -.1, .25, 'steel', .05, 0) for x in (83.6, 93.6, 103.6, 113.6, 123.6)]
    o = plate('frame', R(20.6, 55, 43, 89.6, 2.4), B, .7, 'frame', .8); hole(o, R(24, 58.6, 39.6, 86, 1), 3.2, 'dark', .7, .6); P += [bevel(o, .32)]+[slab(R(24.6+3.8*k, 59, 26.6+3.8*k, 85.6), -2.6, -.6, 'frame', .4, .2) for k in range(4)]
    P += [pp(B, ((68, 58), (129, 58), (129, 66), (108, 66), (108, 70), (100, 66), (84, 63), (68, 63)), -2.2, 'frame', .4, .25), slab(R(109.4, 67, 129, 76.4), B, -1.2, 'frame', .5, .3), slab(R(70.6, 65, 81.4, 71.6, .4), B, .5, 'frame', .5, .3), slab(R(86, 65.4, 93.6, 68.2, .2), -2, .8, 'steel', .2, .12)]
    o = plate('cross', R(105.6, 78, 129, 92.6), B, -.2, 'frame', .5); P += [bevel(o, .3)]+[beam((111, 81), (125, 90), 1.2, -.4, .25, 'frame', .1), beam((111, 90), (125, 81), 1.2, -.4, .12, 'frame', .1)]
    # the valve: a bowl, a heavy scroll around it and an arm with two pins
    c = (76, 81); P += [cyl('bowl', (-5, *p2(*c)), X, 27.6, 2.4, 48, 'frame', 26), pp(B, ring(*c, 27.6, 17.4, -.35, 2.45, 22), 1.0, 'paint', 1.6, .4), pp(B, ring(*c, 28.6, 21, 2.62, 3.9, 10), -.4, 'frame', 1.0, .35), cyl('inner', (-2.8, *p2(*c)), X, 16, 1.6, 36, 'dark', 14.6)]
    P += [bevel(plate('arm', capsule(73.4, 80, 11, 6.2, .72), -1.4, .6, 'frame', .8), .32), bevel(plate('slot', capsule(73.4, 80, 9.4, 3.2, .72), .4, 1.2, 'dark', .3), .2)]+[cyl('pin', (1, *p2(x, y)), X, 1.4, .7, 10, 'steel', 1.1) for x, y in ((70, 77.6), (77, 82.8))]+[cyl('cap', (-3, *p2(63.6, 74)), X, 4.4, 4.2, 20, 'frame', 3.6), cyl('hole', (1.1, *p2(63.6, 74)), X, 2.2, .3, 12, 'dark', 2), cyl('knob', (-2.2, *p2(52, 75.6)), X, 3.2, 2.2, 14, 'frame', 2.5)]
    P += [beam((55, 95.6), (62.6, 84.6), 2.2, -1.6, 1.5, 'steel', .2), beam((54, 97), (60, 102), 3.8, -2, 1.3, 'frame', .25), slab(R(75, 97, 79.6, 100.6, .3), .8, 1.7, 'steel', .2, .12), slab(R(75.6, 100.6, 78.4, 107), .6, 1.4, 'dark', .15, .1)]+[beam((56+2.6*k, 106.4+k), (59+2.6*k, 109.4+k), 1.6, B, -.6, 'frame', .15) for k in range(3)]
    P += [slab(R(-1, 116.6, 12, 129), B, -1, 'frame', .4, .25), slab(R(13, 100.8, 33.6, 122.8, .8), B, .3, 'frame', .6, .32), slab(R(15.4, 103, 31, 120.6, .4), .1, .8, 'frame', .3, .2)]+rivets([(x, y) for x in (16.6, 28.4) for y in (104.4, 119.4)], .3, .8, .8, 6, 'steel')
    o = plate('dial', R(36, 109.4, 82.6, 126.4, 1.6), B, .5, 'frame', .7); hole(o, R(41, 113, 59, 123.4, .8), 1.6, 'rubber', .5, .4); P += [bevel(o, .3)]+[slab(R(x, y, x+4.4, y+1.6, .5), .4, .85, 'dark', .1, 0) for x in (64, 70, 76) for y in (113.6, 121.2)]
    P += [pp(B, ((106, 94), (129, 94), (129, 124.6), (84, 124.6), (84, 116), (92, 113), (100, 106)), 0, 'paint', .6, .32), slab(R(-1, 127, 129, 131), B, -1, 'frame', .3, .2)]+[slab(R(x, 115.8, x+1, 119), -.1, .25, 'steel', .05, 0) for x in (92, 102, 112, 122)]+[slab(R(113, 97, 125.6, 101, .2), -.1, .25, 'dark', .08, 0)]; return done('sopanel28', P, 128, 128)

def reactorwalla3():   # plain plinth over two ledges and a row of teeth, 64 x 128
    scale(1, 128); B = -4.4; P = [ground(64, 128, 4.2), slab(R(-1, -1, 65, 3.8), B, .4, 'frame', .5, .3), slab(R(-1, 4.6, 65, 6), B, -.9, 'frame', .2, .1), fold(-1, 65, [(6.8, -.4), (7.4, 0), (96, 0), (102.6, .7), (103.2, .3)], 'paint', B)]
    P += [fold(-1, 65, [(104, -.2), (104.8, .7), (107.2, .9), (108, .2)], 'frame', B), fold(-1, 65, [(108.8, -.6), (109.8, .1), (111.4, .1), (112, -.6)], 'frame', B), slab(R(-1, 112, 65, 117), B, -1.6, 'dark', .1, 0)]+[slab(R(5.333*k-1.7, 112, 5.333*k+1.7, 116.6), -1.8, .1, 'frame', .35, .2) for k in range(13)]
    return done('reactorwalla3', P+[fold(-1, 65, [(117.8, -.5), (119, .2), (123, .4), (125, -.3)], 'frame', B), slab(R(-1, 125.8, 65, 131), B, -.5, 'frame', .3, .2)]+rivets([(x, y) for x in (6, 58) for y in (12, 90)], 0, .85, .3, 8, 'frame'), 64, 128)

# ---- frame with sunken fields, an X in the middle, 64 x 128 (cavwafpanel3)
def cavwafpanel3():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8)]
    a = plate('upper', R(-1, -1, 65, 95), B, 0, 'paint', .4); b = plate('lower', R(-1, 96.4, 65, 129), B, 0, 'paint', .4); g = lambda o, q: hole(o, q, 3.2, 'dark', 0, .8)
    [g(a, poly(*q)) for q in (((15.6, 3.4), (48.4, 3.4), (48.4, 11.6), (15.6, 11.6)), ((15.6, 19.4), (48.4, 19.4), (48.4, 32), (39.4, 41), (24.6, 41), (15.6, 32)), ((4, 35), (9.6, 35), (19, 44.4), (19, 51), (9.6, 60.4), (4, 60.4)), ((54.4, 35), (60, 35), (60, 60.4), (54.4, 60.4), (45, 51), (45, 44.4)), ((24.6, 54.4), (39.4, 54.4), (48.4, 63.4), (48.4, 76), (15.6, 76), (15.6, 63.4)), ((15.6, 83.4), (48.4, 83.4), (48.4, 91.6), (15.6, 91.6)))]
    [g(a, R(x, y, x+6.6, y+25, .8)) for x in (3.6, 53.8) for y in (3, 67)]; [g(b, poly(*q)) for q in (((15.6, 99.6), (48.4, 99.6), (48.4, 111.4), (45.4, 114.4), (18.6, 114.4), (15.6, 111.4)), ((15.6, 120.4), (48.4, 120.4), (48.4, 124.6), (15.6, 124.6)))]; [g(b, R(x, 99.6, x+6.6, 124.4, .8)) for x in (3.6, 53.8)]
    P += [bevel(a, .28), bevel(b, .28)]+[slab(R(x+1.6, y+4, x+5, y+20, .4), -3.4, -.4, 'frame', .5, .28) for x in (3.6, 53.8) for y in (3, 67)]+[slab(R(23.4, y, 40.6, y+3.4, .3), -.4, .7, 'frame', .35, .22) for y in (11.6, 80, 116.4)]+[slab(R(26, 94, 38.6, 97.4, .3), -.6, .6, 'frame', .3, .2)]
    P += rivets([(x, y) for x in (13, 51) for y in (15.4, 80)]+[(32, 47.6)], 0, 1.3, .5, 8, 'frame'); return done('cavwafpanel3', P, 64, 128)

def stelabwafer3():   # box with sloped sides, eight studs and a slot, 32 x 32
    scale(4, 32); B = -2.8; o = pp(B, ((2, 2), (126, 2), (126, 126), (2, 126)), 0, 'paint', 2.2, .3); hole(o, R(44, 111, 80, 119, .6), 1.6, 'dark', -.2, .1)
    return done('stelabwafer3', [ground(128, 128, 2.6), o]+[cyl('stud', (-.1, *p2(x, y)), X, .95, .3, 10, 'dark', .75) for x in (52, 75) for y in (28, 48, 70, 92)], 32, 32)

# ---- tall grille of open slats over two clasps and a sign, 32 x 128 (sopanel15)
def sopanel15():
    scale(1, 128); B = -4; P = [ground(32, 128, 3.8, 'rubber'), slab(R(.4, -1, 15.4, 4.6), B, .2, 'paint', .35, .25), slab(R(16.4, -1, 31.6, 4.6), B, .2, 'paint', .35, .25), slab(R(5, 86, 27, 91), B, -.6, 'paint', .35, .22)]
    P += [slab(R(x0, y0, x1, y1), B, 0, 'paint', .35, .25) for x0, x1 in ((.4, 5), (27, 31.6)) for y0, y1 in ((5.6, 15.4), (16.4, 69), (71, 91))]+[lean(5.6, 9.6*0+5.8+8*k, 26.4, 9.8+8*k, -.2, -2.0, 'frame', -3.4) for k in range(10)]
    P += [slab(R(x, y, x+3.6, y+1.2, .2), -.7, .1, 'steel', .1, 0) for x in (7, 21) for y in (7.6, 13.6, 21.8, 71.6, 79.8)][:0]+[slab(R(x, 68.6, x+3.4, 71.4), -.2, .5, 'steel', .15, .1) for x in (1, 27.6)]+[slab(R(-1, 91.8, 33, 104.4), B, -1.5, 'frame', .35, .22)]
    P += [pp(B, q, .8, 'frame', .7, .32) for q in (((-1, 93.6), (9, 93.6), (11, 95.6), (11, 101.6), (9, 103.6), (-1, 103.6)), ((23, 93.6), (33, 93.6), (33, 103.6), (23, 103.6), (21, 101.6), (21, 95.6)))]+[slab(R(3, 105.2, 29, 107.6), B, -.8, 'dark', .2, .12), slab(R(2, 108.4, 30, 126.4, 1.2), B, .5, 'paint', .8, .35), pp(.4, ((16, 113), (26, 123), (6, 123)), .75, 'steel', .1, 0)]
    P += [slab(R(-1, 112, 1, 123), B, -.8, 'frame', .25, .15), slab(R(31, 112, 33, 123), B, -.8, 'frame', .25, .15), slab(R(-1, 127.4, 33, 131), B, -.8, 'frame', .2, .1)]+rivets([(x, y) for x in (3, 29) for y in (96, 101.2)], .8, .5, .25, 6, 'steel')+rivets([(x, 2) for x in (3, 29)], .2, .6, .25, 6, 'steel'); return done('sopanel15', P, 32, 128)

def striplight3():   # strip light: glass in a rounded frame between two clips, 64 x 32
    scale(4, 32); B = -3; o = plate('frame', R(3, 2, 253, 126, 14), B, .2, 'paint', .8); hole(o, R(24, 14, 232, 112, 4), 2.4, 'dark', .2, .5); [hole(o, R(x, 38, x+16, 95), 2, 'rubber', .2, .1) for x in (0.6, 239.4)]
    return done('striplight3', thin([ground(256, 128, 2.8), bevel(o, .28), slab(R(29, 19, 227, 108, 4), -2.4, -.5, 'lamp', .5, .3)]+[slab(R(x, 46, x+7, 88, .6), -2, .1, 'frame', .2, .12) for x in (5, 244)], 3.0, .36), 64, 32)

# ---- washroom wall: a long shelf slot, two trays below, a rail with a handle at its foot, 128 x 128 (rfwallpanel02)
def rfwallpanel02():
    scale(1, 128); B = -4; P = [ground(128, 128, 3.8), fold(-1, 129, [(-1, .3), (4, .8), (12, .2), (21, 0), (21.6, -.3)], 'paint', B)]; o = plate('wall', R(1, 22.6, 127, 113.6), B, 0, 'paint', .4); hole(o, R(14.6, 34, 113.4, 40, .4), 2.4, 'dark', 0, .6); [hole(o, R(14.6, y, 113.4, y+7, .4), 1.0, 'paint', 0, .4) for y in (96.4, 105.4)]
    P += [bevel(o, .3), slab(R(15, 24, 113, 32, .4), -.1, .22, 'paint', .15, .1)]+[slab(R(x, y, x+8, y+1.4, .2), -.1, .45, 'frame', .12, 0) for x in (17, 103) for y in (28.6,)]+[slab(R(x, y, x+8, y+1.4, .2), -1, -.2, 'frame', .12, 0) for x in (17, 103) for y in (100.6, 108.4)]+rivets([(x, y) for x in (7, 13, 15, 21, 23, 28, 99, 105, 107, 113, 115, 121) for y in (6, 9)], .6, .7, .3, 6, 'steel')
    P += [beam(a, b, 1.2, -.1, .4, 'frame', .1) for a, b in (((5, 24), (8, 27)), ((120, 27), (123, 24)), ((5, 111), (8, 108)), ((120, 108), (123, 111)))]+[fold(-1, 129, [(114.4, -.6), (121, .6), (126, .6), (127.4, -.6)], 'frame', B), slab(R(49, 116.6, 79, 119.6, .3), -.4, .9, 'dark', .2, .12)]+[slab(R(x, y, x+3, y+1.2), -.4, .7, 'dark', .1, 0) for x in (12.6, 112.4) for y in (116.4, 118.4)]
    P += [tube([(9.4, 111), (9.4, 124), (12, 125.4)], .55, 1.0, 'frame', 8), tube([(118.6, 111), (118.6, 124), (116, 125.4)], .55, 1.0, 'frame', 8)]; return done('rfwallpanel02', P, 128, 128)
