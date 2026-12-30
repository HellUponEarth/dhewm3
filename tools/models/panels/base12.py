# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the twelfth batch: Mars City's wide plates and columns, laboratory walls with hoses and crates, grilles, tread plate,
the factory's boards from outside. Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule, lean
from base6 import rivets
from walls import scale, tube

# ---- wide plate under a sunken rail, 128 x 64 (mcityc11)
def mcityc11():
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8), fold(-4, 260, [(29, -2.4), (34, -1.4), (52.4, 0)], 'paint', B), fold(-4, 260, [(116.6, 0), (126.4, -1.8), (129, -1.8)], 'paint', B)]
    o = plate('face', R(-2, 52, 258, 117), B, 0, 'paint'); [hole(o, R(x, y, x+16.4, y+3.4), .9, 'dark', 0, .25) for y, x0 in ((59, 56), (83, 24), (109, 56)) for x in range(x0, 256, 64)]; P.append(o)
    P += [slab(R(-4, y, 260, y+h), B, d, 'frame', .25, .2) for y, h, d in ((-3, 5, -.4), (4.4, 6, -2.2), (12.6, 9, -2.6), (23.4, 3.4, -1.6))]+[slab(R(x, -4, x+8, 28), B, -.1, 'frame', .35, .25) for x in (-4, 124, 252)]
    P += [slab(R(x0, 13, x1, y1, 1), B, d, 'paint', .4, .25) for x0, x1, y1, d in ((108, 122.6, 24.6, -.9), (134, 182, 24.6, -1.2), (14, 34, 21, -1.4), (206, 232, 21, -1.4))]+[slab(R(24, 36, 55, 40.6, 1), -1.4, .1, 'frame', .3, .2)]
    P += rivets([(x, y) for x in (112, 118.6, 138, 178) for y in (18.6,)], -1.2, .7, .45, 6)+rivets([(x, 55.4) for x in range(8, 256, 24)], 0, .65, .3, 6, 'frame'); return done('mcityc11', P, 128, 64)

# ---- corrugated sheet between two rails, 128 x 64 (corrugated01_4_fin)
def corrugated01():
    import kit
    scale(2, 64); n = 10; ys = [-2+k*8/n for k in range(int(132*n/8)+1)]; f = lambda y: -1.5+1.3*math.cos(2*math.pi*(y-4)/8)
    r = [[(f(y), y, z) for y in ys]+[(-3.8, ys[-1], z), (-3.8, ys[0], z)] for z in (3, 61)]; P = [kit.loft('sheet', r, 'paint')]
    P += [fold(-4, 260, [(y0, -1.8), (y0+5, .2), (y1-5, .2), (y1, -1.8)], 'frame', -4) for y0, y1 in ((-1, 23), (105, 129))]+rivets([(x, y) for x in (32, 96, 160, 224) for y in (14, 119)], .2, 1.3, .55, 8, 'frame'); return done('corrugated01', P, 128, 64)

def ghoventtrim():   # slotted strip beside a plate that a notch opens, 32 x 64
    scale(2, 64); B = -3; P = [ground(64, 128, 2.9)]; o = plate('strip', R(.6, .6, 30.6, 127.4), B, 0, 'paint', .5); [hole(o, capsule(15.6, 16+32*k, 9.4, 2.9, -.82), 2.0, 'dark', 0, .35) for k in range(4)]; P.append(bevel(o, .25))
    P += [bevel(plate('plate', poly((32.6, .6), (63.4, .6), (63.4, 127.4), (32.6, 127.4), (32.6, 110), (39, 105.6), (39, 22), (32.6, 17.6)), B, -.2, 'paint', .5), .25), slab(R(31, 24, 40, 104), B, -2, 'frame', 0, .1)]+rivets([(x, y) for x in (40.4, 56.4) for y in (11, 117)], -.2, 1.3, .5, 8, 'frame'); return done('ghoventtrim', P, 32, 64)

# ---- blue plates over a bundle of pipes, 128 x 128 (lfwall13a)
def lfwall13a():
    scale(1, 128); B = -5; P = [ground(128, 128, 4.8)]; pp = lambda pts, top, mat='paint', t=.5, w=.3: bevel(plate('plate', poly(*pts), B, top, mat, t), w)
    o = plate('upper', poly((3, .5), (127.4, .5), (127.4, 33), (76, 33), (52, 57), (27, 57), (27, 18.6), (3, 18.6)), B, 0, 'paint', .5); [hole(o, R(*r), 1.0, 'dark', 0, .2) for r in ((5.8, 7.2, 7.8, 16), (122.4, 7.2, 124, 18), (29.6, 19.6, 33.6, 34))]; hole(o, capsule(61.6, 43, 15, 1.3, -.8), 1.0, 'dark', 0, .2); P.append(bevel(o, .3))
    o = plate('lower', poly((27, 63), (54, 63), (80, 38), (127.4, 38), (127.4, 66.4), (91, 66.4), (85, 72), (80, 72), (67, 85), (62, 85), (54, 93), (54, 96), (58, 100), (53, 105), (27, 105)), B, -.2, 'paint', .6); [hole(o, R(*r), 1.0, 'dark', -.2, .2) for r in ((94, 42, 98, 51.6), (116, 60.4, 125, 64.4), (30, 66, 34, 75))]; P.append(bevel(o, .32))
    P += [slab(R(30.4, 28.8, 32.8, 33.2), -1, .1, 'frame', .15, .1), slab(R(94.8, 47.4, 97.2, 50.8), -1.2, -.1, 'frame', .15, .1), slab(R(30.8, 71, 33.2, 74.2), -1.2, -.1, 'frame', .15, .1), lean(-1, -2, 129, 2.4, -1.6, .35, 'frame', B)]
    P += [beam(a, b, 2.6, B, -1.5, 'frame', .3) for a, b in (((25, 60), (53.4, 60)), ((52.6, 60.6), (78, 35.6)), ((77, 35.6), (130, 35.6)))]+[beam((x, 35.6), (x+w, 35.6), 3.4, -2, -.9, 'frame', .2) for x, w in ((82, 12), (98, 18), (120, 5))]+[beam((28, 60), (40, 60), 3.4, -2, -.9, 'frame', .2)]
    P += [pp(((62, 92), (65, 88.6), (68, 88.6), (79.6, 77), (81.8, 79), (81.8, 90), (67.6, 103.4), (64.4, 100.6), (64.4, 95.6)), .5), beam((66, 82.6), (75, 74), 1.7, -.4, .3, 'frame', .15)]
    for r, pts in ((2.7, ((130, 75.4), (98, 75.4), (66, 107.6), (44, 107.6))), (2.7, ((130, 81.4), (100, 81.4), (67, 113.6), (40, 113.6))), (2.6, ((130, 87.6), (103.6, 87.6), (71, 119.4), (48, 119.4))), (3.5, ((130, 94.2), (104.6, 94.2), (74.6, 125), (58, 125)))): P.append(tube(pts, r, -1.5-r*.35, 'frame', 10, 8, 3))
    P += [cyl('sleeve', (-2.2, *p2(x, y)), Y, r, w, 12, 'frame') for x, y, r, w in ((42, 107.6, 3.2, 15), (110, 87.6, 3.2, 6), (47, 119.4, 3.2, 9), (108, 75.4, 3.3, 7))]
    o = plate('foot', poly((79, 127.6), (104.6, 101), (127.4, 101), (127.4, 127.6)), B, 0, 'paint', .5); [hole(o, R(116.4, y0, 126, y1), .9, 'dark', 0, .2) for y0, y1 in ((102.6, 107), (111, 120))]; P += [bevel(o, .3), slab(R(118, 112.6, 124.6, 118.6, .3), -1, -.2, 'frame', .25, .15), pp(((26.6, 109), (33, 109), (28, 116), (28, 121), (32, 127.6), (26.6, 127.6)), -.8, 'frame', .15, .1), slab(R(29, 117.4, 53, 129, 2), B, -1.7, 'frame', .4, .25)]+[cyl('knob', (-1.8, *p2(x, 123.4)), X, 2.7, 1.1, 14, 'frame', 1.9) for x in (34.6, 45)]
    o = plate('column', R(2.6, 20.8, 24, 89.6, 2), B, -.3, 'paint', .5); hole(o, R(5.4, 80.6, 21.4, 89, .5), 1.4, 'rubber', -.3, .5); P += [bevel(o, .3), slab(R(4.6, 30, 22.2, 67.6, 1), -.6, .7, 'frame', .6, .35)]+[slab(R(x, y, x+1.8, y+3.4, .2), .5, .85, 'dark', .1, .08) for x in (6.2, 18.8) for y in (31.4, 62.6)]
    o = plate('box', R(3, 99.6, 23.6, 127.6), B, -.3, 'paint', .4); hole(o, R(5.4, 113.4, 21.4, 128.6), 1.8, 'rubber', -.3, .4); P += [bevel(o, .28), slab(R(2, 91, 24.4, 98, .3), B, .3, 'frame', .5, .3), cyl('knob', (-.32, *p2(19, 104.4)), X, 2.4, .8, 12, 'frame', 1.7)]+[slab(R(x, 109.6, x+4, 111.6, .3), -.4, .1, 'frame', .15, .1) for x in (4.6, 17.8)]
    P += rivets([(x, y) for x in (30, 47, 65, 84, 101) for y in (3.8, 11.4)]+[(36, 70), (53, 70), (36, 79), (53, 79), (108, 52)], 0, .62, .3, 6, 'frame'); return done('lfwall13a', P, 128, 128)

# ---- cream plates around a knot of hoses, 128 x 128 (sopanel24)
def sopanel24():
    scale(1, 128); B = -6; P = [ground(128, 128, 5.8)]; pp = lambda pts, top, mat='paint', t=.5, w=.3: bevel(plate('plate', poly(*pts), B, top, mat, t), w)
    o = plate('a', poly((-2, 6), (17, 6), (18.4, 8), (21, 8), (22, 6), (38.4, 6), (38.4, 29), (18, 39.8), (14.6, 39.8), (14.6, 37.4), (11.4, 37.4), (11.4, 39.8), (-2, 39.8)), B, 0, 'paint', .5); hole(o, regular(10.6, 16, 2.7), 1.6, 'dark', 0, .3); hole(o, R(17, 10.4, 20.2, 19.4), 1.2, 'dark', 0, .2); P += [bevel(o, .3), slab(R(-2, -2, 36.6, 4.4), B, -.5, 'paint', .4, .25)]
    P += [pp(((72, -2), (130, -2), (130, 16.4), (116, 16.4), (115, 13.6), (112.6, 13.6), (111.6, 16.4), (105.4, 16.4), (104.4, 13.6), (102, 13.6), (101, 16.4), (73.6, 16.4)), 0), slab(R(78.6, 4.2, 125, 11.4, .4), -.5, .3, 'frame', .3, .2), pp(((58, 22), (66, 22), (72, 18), (130, 18), (130, 38.2), (81, 38.2), (77, 34), (70, 32.6), (66, 27), (58, 25)), -.3)]
    P += [slab(R(73+7*k+3.5*(j % 2), 21+2.4*j, 76.6+7*k+3.5*(j % 2), 22.1+2.4*j), -.5, -.24, 'rubber', 0, 0) for j in range(5) for k in range(7)]
    o = plate('main', poly((31, 62), (35.6, 58.4), (43.6, 58.4), (46, 50), (80, 50), (86, 44.4), (130, 44.4), (130, 95.4), (94.6, 95.4), (93.4, 98.6), (91.4, 98.6), (90, 95.4), (84, 95.4), (84, 98.6), (79, 98.6), (76, 96.4), (36, 96.4), (31, 91)), B, 0, 'paint', .7); hole(o, R(57.4, 73.2, 117, 91.2, 3), 1.5, 'frame', 0, 1.1); hole(o, capsule(89, 49.4, 5, 1.2, -.8), .9, 'dark', 0, .2); hole(o, capsule(36.6, 89, 6, 1.4, -.75), .9, 'dark', 0, .2); P.append(bevel(o, .35))
    P += [slab(R(104.8, y, 112.6, y+2.2, .2), -1.7, -1.1, 'dark', .15, .1) for y in (76.8, 85.6)]
    P += [tube(pts, r, x, 'frame', 14, 14, 5) for pts, r, x in ((((71, 8.6), (56, 8.6), (45, 20), (50, 32), (40, 42)), 5.2, -3), (((37, 40), (20, 44), (6, 52), (4, 63), (10, 74)), 3.0, -2.8), (((40, 44), (22, 46), (14, 56), (16, 66), (29, 74)), 3.4, -2.2), (((44, 52), (33, 50), (24, 58)), 3.2, -3))]
    P += [beam(a, b, w, B, x, 'frame', .4) for a, b, w, x in (((41, 12), (51, 4.6), 13, .4), ((36, 41), (49, 31), 12, .3), ((54, 35), (65, 27.6), 8.6, .6), ((33, 47), (36.6, 57), 6, -.4))]+[slab(R(66, 5, 76, 13.6, .5), B, .7, 'frame', .4, .25), cyl('disc', (.38, *p2(46, 17.6)), X, 3.4, .5, 14, 'dark', 3), slab(R(67, 36, 80, 44, .6), B, .2, 'frame', .4, .25), slab(R(71, 32.4, 77.4, 39, .6), B, .6, 'frame', .4, .25)]
    P += [pp(((-2, 73), (15, 73), (17, 75.6), (21.4, 78), (21.4, 116), (17.4, 119.4), (14, 119.4), (13.4, 117), (7.4, 117), (6.6, 119.4), (-2, 119.4)), -.1), slab(R(-2, 122, 17, 130, .4), B, -.8, 'frame', .4, .25), slab(R(24, 62, 29.6, 91, .6), B, -1.4, 'frame', .5, .3), slab(R(23.4, 98, 30, 130), B, -2, 'frame', .4, .25)]
    P += [slab(R(36, y, x1, y+2, .2), B, -1.6, 'frame', .3, .2) for y, x1 in ((98.6, 76), (101.8, 66))]+[slab(R(88.6, 95, 100, 103.6, 1.6), B, -.3, 'frame', .6, .35), slab(R(103, 96.8, 130, 99.8), B, -.8, 'frame', .3, .2)]+[slab(R(x, 100, x+2.8, 103.8), B, -1.2, 'frame', .2, .15) for x in (105.6, 110.4, 115.2, 120, 124.8)]
    o = plate('low', R(32, 105, 82, 126.4), B, -.6, 'paint', .5); [hole(o, R(58, y, 63, y+2.2), .9, 'dark', -.6, .2) for y in (108.2, 121.4)]; P += [bevel(o, .3), slab(R(27.6, 106, 31.6, 125.4, .4), B, -.2, 'frame', .4, .25), slab(R(66.4, 106.2, 106, 124.2, 2.4), B, .4, 'frame', .8, .4), slab(R(107.6, 105, 131, 125, .6), B, -.3, 'paint', .5, .3), slab(R(98.6, 109.4, 112.8, 121.2, 2), B, .9, 'frame', .5, .3), slab(R(102, 112.4, 109.4, 118.2, .6), .7, 1.05, 'dark', .15, .1)]+[beam(a, b, 1.2, .2, .55, 'dark', .1) for a, b in (((69.6, 110), (84, 120.4)), ((69.6, 120.4), (84, 110)))]
    P += [cyl('screw', (x, *p2(a, b)), X, r, .35, 10, 'dark', r*.8) for x, a, b, r in ((0, 122, 50.6, 1.6), (0, 49, 53.6, 1), (0, 52, 87, 1.7), (0, 53, 75.6, 1), (0, 33.4, 10, 1.2), (0, 30, 27, 1.2), (-.1, 11, 76.4, 1), (-.1, 16, 83.4, 1.7))]; return done('sopanel24', P, 128, 128)
def regular(x, y, r, n=12): return [p2(x+r*math.cos(2*math.pi*k/n), y+r*math.sin(2*math.pi*k/n)) for k in range(n)][::-1]

def mcityc3():   # narrow column of three plates between channels, 32 x 128
    scale(1, 128); B = -3; P = [ground(32, 128, 2.8)]+[slab(R(3.9, y0, 28.1, y1), B, 0, 'paint', .35, .25) for y0, y1 in ((-3, 47.6), (48.2, 79.2), (79.8, 119.4))]+[slab(R(x, -3, x+3.4, 119.4), B, -.1, 'frame', .3, .2) for x in (-1.6, 30.2)]
    P += [slab(R(x, y, x+2.6, y+2, .1), B, -.9, 'frame', .15, .1) for x in (1.6, 27.8) for y in (7, 18, 32, 50, 63, 82, 96, 114)]+[slab(R(9.4, 110.8, 23, 118, .4), -.3, .3, 'frame', .2, .15), slab(R(5, 80.8, 27, 84.6, .3), -.2, .25, 'frame', .15, .12), slab(R(-2, 120, 34, 131), B, -.6, 'frame', .4, .25)]+[slab(R(x, 122, x+7.6, 131, .4), -1, .1, 'frame', .35, .22) for x in (-2, 26.4)]
    P += [slab(R(x, y, x+1.4, y+1.2), .2, .5, 'dark', .1, 0) for x in (10.8, 13.4, 16.2, 20.4) for y in (112, 115)]+rivets([(x, y) for x in (7, 25) for y in (30, 66)]+[(17, 24), (17, 40)], 0, .5, .26, 6, 'frame'); return done('mcityc3', P, 32, 128)

# ---- plate with a wire grille between two handles, 128 x 32 (lfwall19)
def lfwall19():
    scale(4, 32); B = -3; P = [ground(512, 128, 2.8)]
    for m in (0, 1):
        g = (lambda x0, x1: (512-x1, 512-x0)) if m else (lambda x0, x1: (x0, x1)); r = lambda x0, y0, x1, y1, c=0: R(g(x0, x1)[0], y0, g(x0, x1)[1], y1, c); o = plate('side', r(4, 5, 187, 123), B, 0, 'paint', 1.3); hole(o, r(130, 20, 183, 109, 6), .8, 'paint', 0, .6); P.append(bevel(o, .3))
        f = lambda x: 512-x if m else x; h = [(f(x), y) for x, y in ((145, 51), (161, 43), (179, 43), (179, 83), (161, 83), (145, 75))]; P += [bevel(plate('handle', poly(*(h[::-1] if m else h)), -1, .5, 'frame', .3), .15), slab(r(163, 48, 175, 78), .4, .8, 'steel', .15, .1)]+rivets([(f(x), y) for x, y in ((36, 43), (76, 63), (117, 43), (36, 82), (117, 82))], 0, 1.2, .45, 10, 'frame')
    o = plate('middle', R(195, 4, 317, 124), B, -.1, 'paint', .7); hole(o, R(205, 31, 307, 93, 5), 2.5, 'rubber', -.1, .3); P += [bevel(o, .28)]; e = lambda x0, y0, x1, y1: beam((x0, y0), (x1, y1), 3, -1.5, -.75, 'frame', .1)
    for k in range(7):
        cx = 206.5+16.5*k
        for j in range(3):
            cy = 31+31*j+(15.5 if k % 2 else 0)
            if cy < 96: P += [e(cx-5.5, cy-15.5, cx+5.5, cy-15.5)]*(cy-15.5 > 32)+[e(cx+5.5, cy-15.5, cx+11, cy), e(cx+11, cy, cx+5.5, cy+15.5)]
    P += [slab(R(x, y, x+22, y+11), -1, .7, 'steel' if y > 60 else 'frame', .25, .15) for x in (225, 265) for y in (24, 90)]+[slab(R(x, y, x+17, y+6), -.3, .15, 'dark', .15, .1) for x in (205, 290) for y in (15, 106)]; return done('lfwall19', P, 128, 32)

def lfwall25():   # bolted plate with two latches, 128 x 32
    scale(4, 32); B = -3; P = [ground(512, 128, 2.8), bevel(plate('tray', poly((3, 8), (8, 3), (58, 3), (66, 6), (164, 6), (174, 3), (338, 3), (348, 6), (446, 6), (454, 3), (504, 3), (509, 8), (509, 120), (504, 125), (454, 125), (446, 122), (348, 122), (338, 125), (174, 125), (164, 122), (66, 122), (58, 125), (8, 125), (3, 120)), B, -.7, 'frame', .8), .3)]
    o = plate('face', R(12, 19, 500, 107), B, 0, 'paint', .4); [hole(o, R(x, 40, x+9, 84), 1.0, 'dark', 0, .3) for x in (22, 481)]; [hole(o, R(x-8, 53, x+8, 66), 1.0, 'dark', 0, .2) for x in (116, 396)]; P += [bevel(o, .25)]+[slab(R(190, y, 324, y+7), -1, -.3, 'frame', .25, .15) for y in (7, 113)]
    P += rivets([(f, y) for x, y in ((51, 63), (80, 44), (80, 82), (152, 44), (152, 82)) for f in (x, 512-x)]+[(256, 44), (256, 82)], 0, 1.55, .4, 10, 'frame')+rivets([(f, y) for x, y in ((51, 63), (80, 44), (80, 82), (152, 44), (152, 82)) for f in (x, 512-x)]+[(256, 44), (256, 82)], .38, .75, .3, 6)
    for x in (116, 396): P += [cyl('eye', (-.1, *p2(x, 19)), X, 3.0, .9, 14, 'frame', 2.2), slab(R(x-4, 18, x+4, 41), 0, 1.0, 'steel', .25, .15), cyl('disc', (-.1, *p2(x, 98)), X, 5.2, .9, 18, 'frame', 4.0), slab(R(x-7, 60, x+7, 106), 0, 1.2, 'frame', .3, .18)]
    return done('lfwall25', P, 128, 32)

def sopanel34():   # tread plate in a frame, nothing stands above the frame, 64 x 64
    scale(2, 64); P = [ground(128, 128, 1.6, 'paint')]; o = plate('rim', R(.4, .4, 127.6, 127.6), -1.7, 0, 'frame', .3); hole(o, R(4.6, 4.6, 123.4, 123.4, 1), .9, 'paint', 0, .35); P.append(bevel(o, .2)); c = math.cos(math.pi/4)
    for j in range(15):
        for k in range(15):
            x, y, s = 8.4+7.94*k, 8.4+7.94*j, 1 if (j+k) % 2 else -1; u, v = (c*3.7, c*3.7*s), (-c*1.25*s, c*1.25); q = [(x+u[0], y+u[1]), (x+v[0], y+v[1]), (x-u[0], y-u[1]), (x-v[0], y-v[1])]; P.append(tread([p2(*a) for a in q]))
    return done('sopanel34', P, 64, 64)
def tread(q):
    """raised lozenge of a tread plate, eight triangles"""
    m = (sum(a[0] for a in q)/4, sum(a[1] for a in q)/4); bm = bmesh.new(); a = [bm.verts.new((-.95, *v)) for v in q]; b = [bm.verts.new((-.42, m[0]+(v[0]-m[0])*.72, m[1]+(v[1]-m[1])*.5)) for v in q]
    for k in range(4): bm.faces.new((a[k], a[(k+1) % 4], b[(k+1) % 4], b[k]))
    bm.faces.new(b); bm.faces.new(a[::-1]); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('tread', bm, 'paint')

def mcityc27b():   # three wide plates, a rail with clamps across, 128 x 128
    scale(1, 128); B = -3.6; P = [ground(128, 128, 3.4), fold(-3, 131, [(-1, -1.6), (4, -.3), (25.4, 0), (26.4, -.4)], 'paint', B), slab(R(3.6, 10.4, 124.4, 12, .3), -.4, .2, 'frame', .15, .1)]
    o = plate('middle', R(-2, 29, 130, 71.6), B, 0, 'paint', .35); hole(o, regular(64, 43.6, 4.7, 16), 1.0, 'frame', 0, .3); P += [bevel(o, .28), cyl('eye', (-1.02, *p2(64, 43.6)), X, 3.5, .9, 14, 'steel', 2.9), fold(-3, 131, [(71.8, -.2), (77.6, -1.8), (78, -2.4)], 'paint', B)]
    P += [slab(R(-3, 79, 131, 85.4), B, -.4, 'frame', .4, .25), slab(R(-3, 86.2, 131, 88), B, -1.4, 'frame', .2, .15), bevel(plate('latch', poly((56, 71), (72, 71), (72, 74), (68.6, 79), (59.4, 79), (56, 74)), B, .6, 'frame', .4), .2), slab(R(-3, 88.8, 131, 119.2), B, -.1, 'paint', .4, .28)]
    P += [slab(R(x, 70.4, x+6, 83.4, .4), B, .7, 'frame', .35, .22) for x in (7.4, 114.6)]+[slab(R(x, 27, x+4, 30.4, .3), B, .2, 'frame', .2, .15) for x in (14, 46, 62, 78, 110)]+[slab(R(-3, 120.2, 131, 123.4), B, -1, 'frame', .3, .2), slab(R(-3, 124, 131, 131), B, -.4, 'frame', .3, .2)]+[slab(R(x, 122.6, x+6, 131, .4), B, .1, 'frame', .3, .2) for x in (-1, 123)]
    P += [slab(R(x, 42, x+6.6, 45.4, .2), -.2, .14, 'dark', .1, .08) for x in (51.4, 70)]+[slab(R(x, y, x+5.6, y+2, .2), -.3, .1, 'dark', .1, .08) for x in (5.4, 117) for y in (93, 117)]+[slab(R(x, 88, x+7, 89.6, .2), -1, .2, 'frame', .15, .1) for x in (30, 60.4, 91)]
    P += rivets([(x, y) for x in (8, 40, 88, 120) for y in (20.4,)]+[(x, y) for x in (3, 125) for y in (35, 68)]+[(x, y) for x in (17, 111) for y in (105.6, 116)], 0, .7, .32, 6, 'frame'); return done('mcityc27b', P, 128, 128)

def mchangar11():   # plate braced crosswise between two posts, 128 x 64
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8), slab(R(22.4, 2, 233.6, 126), B, -.4, 'paint', 1.6, .35)]+[beam(a, b, 6.4, -.6, .75, 'paint', .45) for a, b in (((60, 13), (196, 114)), ((196, 13), (60, 114)))]
    P += [slab(R(x0, -3, x1, 131), B, .4, 'frame', 1.0, .35) for x0, x1 in ((12.4, 21.6), (234.4, 243.6))]+[slab(R(x0, y0, x1, y1), B, d, 'paint', .4, .25) for x0, x1 in ((-6, 11.4), (244.6, 262)) for y0, y1, d in ((-3, 24, -.6), (32, 96, -.9), (105, 131, -.6))]+[slab(R(x0, y, x1, y+7), B, -.1, 'frame', .35, .22) for x0, x1 in ((-6, 9.6), (246.4, 262)) for y in (24.6, 97.4)]
    P += [slab(R(x, y, x+12, y+6), -.6, .5, 'steel', .4, .2) for x in (32, 212) for y in (9, 111)]+[slab(R(x, 22+16*k, x+5, 25+16*k), -.6, .05, 'frame', .2, .12) for x in (32, 219) for k in range(6)]+[bevel(plate('hub', regular(128, 63.5, 9, 8), -.6, 1.0, 'frame', .5), .2)]+rivets([(128, 63.5)], 1.0, 1.6, .4, 8); return done('mchangar11', P, 128, 64)

def mcityc32():   # two square lids and a tall one with braces, 128 x 128
    scale(1, 128); B = -4; P = [ground(128, 128, 3.8)]+[slab(R(*r), B, 0, 'paint', 1.8, .4) for r in ((1.8, 3, 59.6, 57.8), (1.8, 68.6, 59.6, 125), (67, 3, 126.4, 125))]
    P += [slab(R(x, -3, x+w, 131), B, d, 'frame', .35, .25) for x, w, d in ((-1.8, 3, -.5), (60.6, 5.4, -1.0), (127.2, 3, -.5))]+[slab(R(.6, 59, 60.8, 61.4), B, -.7, 'frame', .3, .2), slab(R(.6, 62.2, 60.8, 64.6), B, -1.4, 'frame', .2, .15), slab(R(.6, 65.4, 60.8, 67.6), B, -.7, 'frame', .3, .2)]+[slab(R(62, y, 64.8, y+17, .3), -1.4, -.6, 'dark', .2, .1) for y in (3, 108)]+[slab(R(60, y, 66.6, y+4, .3), B, -.2, 'frame', .3, .2) for y in (32, 90)]
    P += [bevel(plate('lug', poly((x, y), (x+4.4, y), (x+4.4, y+4), (x+3, y+6.4), (x+1.4, y+6.4), (x, y+4)), -.4, .6, 'frame', .25), .15) for x in (8.6, 50.4) for y in (8, 46.4, 73.6, 112)]+[slab(R(x, y, x+4, y+w, .2), B, -.2, 'frame', .2, .15) for x, w in ((4, 3.4), (12, 3.4), (45, 3.4), (53, 3.4)) for y in (61.6,)]
    for x in (73.4, 113.6): P += [slab(R(x, y, x+7.4, y+10.6, .4), -.6, .6, 'frame', .4, .25) for y in (8, 109)]+[slab(R(x+1.4, y, x+6, y+5.6, .2), .4, .85, 'steel', .15, .1) for y in (9.4, 110.6)]+[slab(R(x+2, y, x+5.4, y+1.6, .2), -.2, .15, 'dark', .1, .08) for y in (20, 106)]
    P += [beam(a, b, 2.7, -.4, .8, 'paint', .5) for a, b in (((76, 27), (91, 55)), ((118, 27), (103, 55)), ((91, 72.6), (76, 101)), ((103, 72.6), (118, 101)))]+rivets([(x, y) for x in (75.4, 118.4) for y in (39.6, 63.6, 87.6)]+[(89.6, 69), (104.6, 69)], 0, .95, .45, 8, 'frame'); return done('mcityc32', P, 128, 128)

# ---- column with six latched boxes over a vent, 64 x 128 (lfwall17)
def lfwall17():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8)]
    o = plate('head', poly((8.6, -2), (55.4, -2), (55.4, 41), (50, 41), (47, 37.4), (17, 37.4), (14, 41), (8.6, 41)), B, -.3, 'paint', .5); [hole(o, R(x0, y, x1, y+7.4), 1.2, 'dark', -.3, .25) for x0, x1 in ((10.4, 13.6), (50.4, 53.6)) for y in (1.6, 30)]; P += [bevel(o, .3), slab(R(26, 20, 38, 36.4, .4), B, .7, 'frame', .8, .35), slab(R(27.6, 12, 36.4, 18.6, .3), -.4, .1, 'accent', .15, .1)]+[slab(R(x, -2, x+1.6, 37), -.6, .15, 'paint', .2, .15) for x in (18.4, 23, 40, 44.4)]
    P += [slab(R(x0, -2, x1, 98), B, d, 'paint', .4, .28) for x0, x1, d in ((-1, 4.6, -1), (5.4, 8, -2), (56, 58.6, -2), (59.4, 65, -1))]+[slab(R(x, y, x+2.4, y+5, .3), -2, -.2, 'frame', .2, .15) for x in (6, 55.6) for y in (5, 30.4)]
    P += [bevel(plate('hood', poly((11.4, 43.4), (18, 38.6), (46, 38.6), (52.6, 43.4)), B, .5, 'frame', .5), .25), slab(R(20, 39.6, 44, 42, .3), .3, .75, 'accent', .15, .1)]
    for x in (11.6, 32.6):
        for y in (44, 60.8, 77.6): P += [slab(R(x, y, x+19.8, y+16), B, .1, 'frame', 1.8, .45), slab(R(x+7, y+3.4, x+13, y+5.4), 0, .8, 'steel', .2, .12), slab(R(x+7.8, y+5.2, x+12.2, y+8.8, .4), 0, .6, 'frame', .25, .15)]+rivets([(x+a, y+12.6) for a in (6, 14)], .1, .5, .25, 6, 'frame')
    P += [slab(R(10.6, 94.4, 53.4, 97.4, .4), B, .2, 'frame', .4, .25)]+[slab(R(x, 93, x+4.6, 99.6, .3), B, .8, 'frame', .3, .2) for x in (20.4, 39)]
    P += [tube(pts, 2.6, -1.8, 'frame', 10, 9, 4) for pts in (((22, 99.6), (15.6, 99.6), (15.6, 121)), ((42, 99.6), (48.4, 99.6), (48.4, 121)))]+[lean(19.4, 99.6+4.6*k, 44.6, 103.6+4.6*k, -2.8, -.6, 'frame', B) for k in range(4)]+[slab(R(18, 118.6+2.4*k, 46, 120.2+2.4*k), B, -.5, 'frame', .25, .15) for k in range(4)]
    P += [bevel(plate('foot', poly(*([(-2, 98.6), (6, 98.6), (8.6, 103), (8.6, 118.4), (12.6, 121), (12.6, 130), (-2, 130)] if s else [(66, 98.6), (66, 130), (51.4, 130), (51.4, 121), (55.4, 118.4), (55.4, 103), (58, 98.6)])), B, -.2, 'frame', .5), .28) for s in (0, 1)]+[slab(R(x, 108, x+3.4, 118, .4), -.5, .35, 'frame', .3, .2) for x in (3.4, 57.2)]
    P += rivets([(x, y) for x in (6.6, 57.4) for y in (69.6, 78.6)], -2, .6, .4, 6, 'frame'); return done('lfwall17', P, 64, 128)

def outfactory8():   # rusty boards leaning out between two gutters, 128 x 128
    scale(1, 128); B = -4.4; P = [ground(128, 128, 4.2)]; tilt = (0, .35, .1, .5, .2, .4, .05, .3)
    for k in range(8):
        x0, x1, d = 16*k+.35, 16*k+15.65, -tilt[k]; e = (46.6,) if k % 2 else (); P += [fold(x0, x1, [(-1, -2.6), (14.6, d-.1)], 'paint', B)]; ys = (15.4, *e, 96.4)
        for a, b in zip(ys, ys[1:]):
            o = plate('board', R(x0, a+.4, x1, b-.4), B, d, 'paint', .4)
            if k in (1, 5) and b > 90: hole(o, R(x0+3, 86, x1-3, 95, .8), 1.6, 'dark', d, .3)
            P.append(bevel(o, .3))
        P.append(fold(x0, x1, [(97, d-.1), (111.4, -2.6)], 'paint', B))
    P += [slab(R(-2, 112.4, 130, 130), B, -1.2, 'frame', .6, .35), slab(R(33, 112, 47, 118, .4), B, -.3, 'frame', .5, .3), slab(R(81, 112, 95, 118, .4), B, -.3, 'frame', .5, .3)]+rivets([(x, y) for x, y in ((4, 118), (12, 118), (8, 123), (17, 123), (100, 118), (108, 118), (104, 123), (113, 123), (62, 121), (70, 121))], -1.2, 1.1, .5, 8, 'frame'); return done('outfactory8', P, 128, 128)

def outfactory2():   # crossed beams over a deep box, 64 x 64
    scale(2, 64); B = -5; P = [ground(128, 128, 4.9)]; o = plate('frame', R(.3, .3, 127.7, 127.7), B, -.4, 'paint'); hole(o, R(21, 8, 109, 119), 4.4, 'paint', -.4, 3.6); P.append(o)
    P += [beam(a, b, 13, B, d, 'paint', .4) for a, b, d in (((22, 14), (108, 112), -.6), ((22, 112), (108, 14), -.7))]+[beam(a, b, 7, -1, .1, 'frame', .3) for a, b in (((27, 20), (44, 39)), ((103, 20), (86, 39)), ((44, 87), (27, 106)), ((86, 87), (103, 106)))]+[bevel(plate('hub', regular(65, 63, 13, 8), B, .2, 'frame', .5), .25)]+rivets([(65, 63)], .2, 2.2, .5, 8)
    P += [slab(R(x0, -3, x1, 131), B, d, 'frame', .5, .3) for x0, x1, d in ((-3, 5, .1), (13.4, 20, 0), (109.6, 116.6, 0), (125, 131, .1))]+[slab(R(x, 74+5*k, x+4.4, 76.6+5*k), -.6, .2, 'dark', .2, .1) for x in (7.2, 118.4) for k in range(4)]+[slab(R(-3, y, 131, y+5), B, -.15, 'frame', .4, .25) for y in (-2, 122)]; return done('outfactory2', P, 64, 64)
