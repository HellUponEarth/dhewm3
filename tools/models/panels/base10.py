# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the tenth batch: the green panels of the caves, shutters, a freight container. Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule, lean
from base6 import frame, rivets
from walls import scale
import base, walls

# ---- the green cave panels share a frame: a door in a deep surround over a base plate with two pulls
def cavern(w, door):
    """the frame of width w. door(x0, x1) gives the parts between the side strips"""
    scale(1, 128); B = -4; P = [ground(w, 128, 3.8)]; q = lambda x: w-x
    o = plate('top', R(.4, .6, w-.4, 94.6, .6), B, 0, 'paint', 1.0); hole(o, R(14.4, 12, w-14.4, 97), 3.2, 'paint', 0, 1.5); [hole(o, R(x, 15, x+6, 84, .4), 1.2, 'paint', 0, .8) for x in (4.2, w-10.2)]; P.append(bevel(o, .35))
    P += [slab(R(x, 88.6, x+7.4, 93.6, .5), -.2, .6, 'frame', .5, .25) for x in (3.4, w-10.8)]
    o = plate('foot', poly((.4, 95.6), (w-.4, 95.6), (w-.4, 118.6), (w-8.4, 127.4), (8.4, 127.4), (.4, 118.6)), B, 0, 'paint', 1.0); hole(o, poly((14.4, 93), (w-14.4, 93), (w-14.4, 110), (w-18, 113.6), (18, 113.6), (14.4, 110)), 2.0, 'paint', 0, 1.2); P.append(bevel(o, .35))
    P += [slab(R(19, 118.4, w-19, 124, .6), -.3, .5, 'paint', .5, .3)]+[slab(R(x, 101, x+6, 108.6, .5), -.3, .55, 'frame', .45, .25) for x in (4.2, w-10.2)]
    P += rivets([(x, y) for x in (7.2, w-7.2) for y in (98.4, 112)]+[(15.4, 120.8), (w-15.4, 120.8)], 0, 1.1, .5, 8); return P+door(15, w-15)

def pull(x):   # a handle under a hood
    return [slab(poly((x-9, 106.4), (x+9, 106.4), (x+9, 113.4), (x+6, 113.4), (x+6, 109.4), (x-6, 109.4), (x-6, 113.4), (x-9, 113.4)), -2.6, .3, 'frame', .5, .3), slab(R(x-5.4, 110.2, x+5.4, 112.6, .4), -2.2, -.6, 'steel', .3, .2)]

def cavvac1():
    def door(a, b):
        o = plate('door', R(22, 21.6, 106, 88.4, .8), -3.6, -.6, 'paint', .8); [hole(o, R(26, y, 102, y+4.2, .4), 1.7, 'rubber', -.6, .5) for y in (25.8, 33.8, 41.8, 65.8, 73.8, 81.8)]
        return [bevel(o, .3)]+[slab(R(x, 39, x+3, 48.6, .4), -1.4, .1, 'frame', .35, .22) for x in (19.8, 105.2)]+pull(34)+pull(94)
    return done('cavvac1', cavern(128, door), 128, 128)

def cavvac4():
    def door(a, b):
        o = plate('door', R(22, 21.6, 106, 88.4, .8), -3.6, -.6, 'paint', .8)
        for m in (1, -1):
            y = lambda v: 55+m*v; pts = [(28.4, y(-27)), (43.6, y(-11.6)), (84.4, y(-11.6)), (99.6, y(-27))]
            cut(o, *[beam(s, t, 4, -2.4, 0, 'rubber', .1) for s, t in zip(pts, pts[1:])], *[beam((x, y(-11.6)-1.6), (x, y(-11.6)+1.6), 3.2, -2.4, 0, 'rubber', .1) for x in (43.8, 84.2)])
        return [o]+[slab(R(x, 39, x+3, 48.6, .4), -1.4, .1, 'frame', .35, .22) for x in (19.8, 105.2)]+pull(34)+pull(94)
    return done('cavvac4', cavern(128, door), 128, 128)

def cavvac2():
    def door(a, b):
        return [slab(R(16.4, 14, 47.6, 93.4, .6), -3.6, -1.6, 'paint', .6, .3)]+[flute(x, 19, 86, 4.6) for x in (23.6, 40.4)]
    return done('cavvac2', cavern(64, door), 64, 128)

def flute(x, y0, y1, r):   # a round swelling pressed into the sheet
    pts = [(x+r*math.cos(t), y0+r-r*math.sin(t)) for t in [math.pi*k/6 for k in range(7)]]+[(x-r*math.cos(t), y1-r+r*math.sin(t)) for t in [math.pi*k/6 for k in range(7)]]
    return slab(poly(*pts), -1.9, .2, 'paint', 1.7, .5)

def cavwall4():   # 64 units wide, drawn twice as large
    scale(2, 64); B = -3.6; P = [ground(128, 128, 3.4)]; o = plate('sheet', R(.6, .6, 127.4, 127.4), B, 0, 'paint', 1.6); hole(o, R(15, 14, 113, 114, 1), 2.8, 'paint', 0, .8)
    P.append(bevel(o, .3)); o = plate('field', R(18, 17, 110, 111, .8), B, -.4, 'paint', .4); [hole(o, R(23.6, y, 104.4, y+7,  .8), 2.0, 'rubber', -.4, .7) for y in range(20, 101, 16)]; P.append(bevel(o, .22))
    P += [slab(R(x, 55, x+6, 74, .8), -.8, .6, 'frame', .4, .25) for x in (9.6, 112.4)]+rivets([(x, y) for x in (7.6, 120.4) for y in (8, 120)], 0, 1.4, .35, 8, 'frame'); return done('cavwall4', P, 64, 64)

def cavpanel1():   # 64 x 32, a leaning sheet in a deep frame
    scale(4, 32); B = -3.6; P = [ground(256, 128, 3.4)]; o = plate('rim', R(1.6, 1.6, 254.4, 126.4), B, 0, 'paint', 1.0); hole(o, R(29, 17, 227, 111, 2), 3.0, 'paint', 0, 1.3); P.append(bevel(o, .3))
    P.append(lean(35, 24, 221, 108, -2.7, -1.0, 'paint', -3.5)); P += rivets([(x, y) for x in (15, 241) for y in (14, 114)], 0, 2.0, .35, 8, 'frame'); return done('cavpanel1', P, 64, 32)

def warshutter1():   # overlapping boards of an old war shutter, 128 x 64
    scale(2, 64); B = -3.4; P = []; pts = [(0, -2.6)]
    for k in range(4): y = 32*k; pts += [(y+1.2, -2.6), (y+5, -1.1), (y+21.6, -.9), (y+23, -.1), (y+30.2, .1), (y+31.2, -.5), (y+32, -2.6)]
    P.append(fold(0, 256, pts, 'paint', B)); return done('warshutter1', P, 128, 64)

# ---- Mars City: freight container side (mchangar1), 128 x 64
def mchangar1():
    scale(2, 64); B = -4.4; P = [ground(256, 128, 4.2)]
    for m in (1, -1):
        q = lambda *p: poly(*[(x if m == 1 else 256-x, y) for x, y in p][::m]); r = lambda x0, y0, x1, y1, c=0: R(min(x0, 256-x1) if m == 1 else 256-x1, y0, x1 if m == 1 else 256-x0, y1, c)
        o = plate('side', r(.6, 11, 63, 95.4, 1), B, -1.6, 'paint', .4); hole(o, r(3.4, 28.4, 60, 92, 1), .8, 'paint', -1.6, .5); P += [bevel(o, .3), slab(r(-4, 19.4, 63, 27, .6), -1.8, -.8, 'paint', .4, .3), slab(r(-4, -4, 84, 9.6), B, -.9, 'paint', .5, .35)]
        P += [slab(r(64, 11, 73, 95.4, .5), B, -1.1, 'paint', .4, .3), slab(r(74, 11, 84, 95.4, .5), B, -.4, 'paint', .4, .3)]
        P += [slab(r(x, 86, x+11, 90.4, .5), -2.6, -1.2, 'dark', .3, .2) for x in (6, 47)]+[slab(r(x, 97.4, x+13, 100.4, .5), -3.6, -1.4, 'frame', .3, .2) for x in (2, 17, 32, 47)]
        o = plate('skirt', r(-4, 101.6, 62.4, 131), B, -.7, 'frame', .8); hole(o, r(7, 119.6, 57, 124.6, 1), 1.6, 'dark', -.7, .4); P += [bevel(o, .35), slab(r(63.4, 101.6, 84, 131, .5), B, -.3, 'frame', .8, .35)]
        P += [slab(r(86, -4, 95.6, 100), B, .7, 'paint', 1.2, .4), slab(r(84.8, 98, 94, 110, .5), -2, .5, 'frame', .5, .3), slab(r(87, 108, 91.6, 122, .5), -2, .1, 'frame', .4, .25), slab(r(102.4, 97, 110.4, 120, .6), -2, .8, 'frame', .5, .35), slab(r(116, 110, 121.6, 116.6, .5), -2, .2, 'frame', .35, .25), slab(r(97, 87, 108.4, 91.4, .5), -.8, .3, 'dark', .3, .2)]
    P += [slab(R(96.6, 29, 159.4, 95.4, .6), B, -.3, 'paint', .5, .35), slab(R(96.6, 18.6, 159.4, 28, .6), B, .1, 'paint', .6, .35), slab(poly((97, -4), (159, -4), (159, 7), (156, 10), (152, 10), (152, 14), (146, 14), (146, 10), (137, 10), (137, 14.4), (120, 14.4), (120, 10), (110, 10), (110, 14), (104, 14), (104, 10), (100, 10), (97, 7)), B, .4, 'paint', .5, .3), slab(R(95, 101.6, 161, 131), B, -.9, 'frame', .6, .3)]
    P += rivets([(x, y) for x in (103, 153) for y in (34, 56, 78)]+[(x, 5) for x in (10, 42, 74, 182, 214, 246)], -.35, 1.4, .35, 8, 'frame'); return done('mchangar1', P, 128, 64)

# ---- narrow strip with ten studs between two slots (skpanelT), 8 x 128
def skpanelT():
    scale(2, 128); B = -2.2; P = [ground(16, 256, 2)]; o = plate('strip', R(.6, .6, 15.4, 255.4, 1), B, 0, 'paint', .5); [hole(o, R(5.4, y, 10.6, y+38, 2), 1.2, 'dark', 0, .3) for y in (7, 212)]; P.append(bevel(o, .25))
    P += [slab(R(4.4, 56+15.6*k, 11.6, 63.6+15.6*k, 1), -.2, .7, 'frame', .35, .22) for k in range(10)]+rivets([(8, 51.6), (8, 209)], 0, 1.4, .3, 6); return done('skpanelT', P, 8, 128)

# ---- sixteen level ribs of a sheet wall (rib_panel)
def rib_panel():
    scale(1, 128); pts = [(0, -2.4)]
    for k in range(16): y = 8*k; pts += [(y+1.6, -2.4), (y+2.7, 0), (y+5.3, 0), (y+6.4, -2.4)]
    P = [fold(0, 128, pts+[(128, -2.4)], 'paint', -3.4)]+rivets([(x, 8*k+4) for k in range(1, 16, 4) for x in (4, 60, 68, 124)], 0, .7, .3, 8, 'frame'); return done('rib_panel', P, 128, 128)
