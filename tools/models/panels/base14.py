# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the fourteenth batch: Mars City drawers and hatches, two large base panels with side channels, the reactor's
plinth, an oval hatch, a lamp and the ribbed factory wall from outside. Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule, lean
from base6 import rivets
from base12 import regular
from base13 import pp, mirror, thin
from walls import scale, tube

# ---- ribbed factory wall with a rusty post and a vent, 480 x 320 (outfactory_new4). Drawn in world units
def outfactory_new4():
    scale(1, 320); B = -9; X1 = lambda x: x*1.875; Y1 = lambda y: y*2.5; P = [ground(480, 320, 6, 'paint')]
    for k in range(-1, 21):
        a, b = X1(12.8*k-.9), X1(12.8*k+7.1)
        if a > X1(149) and b < X1(174) or a < X1(171) and b > X1(153): continue   # the post stands here
        top, end = Y1(9), Y1(88.6) if a < X1(150) and b > X1(103) else Y1(118)
        P.append(pp(B, ((a+4, top), (b-4, top), (b, top+7), (b, end-7), (b-4, end), (a+4, end), (a, end-7), (a, top+7)), 0, 'paint', 3.0, .7))
    P += [slab(R(-6, -6, 486, Y1(7)), B, .6, 'frame', .9, .5), slab(R(-6, Y1(119.6), 486, 326), B, .6, 'frame', .9, .5)]
    for y in (Y1(3.4), Y1(124.6)): P.append(slab(R(X1(123), y-3, X1(133), y+3), .3, 1.4, 'dark', .5, .2))
    P += [slab(R(X1(153.6), Y1(8), X1(171), Y1(118.6)), B, -2.4, 'paint', .7, .4)]+[slab(R(X1(x), Y1(27), X1(x)+5.4, Y1(103)), -2.6, .4, 'paint', 1.0, .5) for x in (156.6, 161.2, 165.8)]
    P += [slab(R(X1(156.6), Y1(y0), X1(168.8), Y1(y1), 1), -2.6, .9, 'frame', .7, .4) for y0, y1 in ((16, 26.4), (103.6, 114.4))]+rivets([(X1(x), Y1(y)) for x in (158.4, 167) for y in (18.6, 24, 106, 112)], .9, 1.5, .7, 8, 'frame')
    o = plate('vent', R(X1(103), Y1(90), X1(151), Y1(115)), B, .8, 'paint', 1.0); hole(o, R(X1(106.6), Y1(93), X1(147.6), Y1(112)), 5, 'rubber', .8, 1.0); P.append(bevel(o, .5))
    P += [lean(X1(106.8), Y1(93.4+2.72*k), X1(147.4), Y1(95.7+2.72*k), -3.4, .5, 'paint', -5) for k in range(7)]
    P += rivets([(X1(x), Y1(y)) for x in (12, 51, 90, 141, 192, 230) for y in (4.4, 122.6)], .6, 1.5, .7, 8, 'frame'); return done('outfactory_new4', P, 480, 320)

# ---- sheet over two deep trays, a stack of lids and two slots above, 128 x 64 (skpanel25)
def skpanel25():
    scale(2, 64); B = -4; P = [ground(256, 128, 3.8), slab(R(-2, 9, 13.6, 78), B, -.5, 'paint', .4, .28), slab(R(-2, 79.6, 13.6, 90), B, -.9, 'paint', .4, .28), slab(R(-2, -2, 13.6, 7.6), B, -.9, 'paint', .4, .28)]
    o = plate('sheet', R(15.6, -2, 258, 78.4), B, 0, 'paint', .45); hole(o, R(18, -3, 42.6, 43, 2), 1.6, 'dark', 0, .6); hole(o, R(92, -3, 138, 17.4, 2), 1.2, 'paint', 0, .7); hole(o, R(198, 6.4, 251, 15.6, 1), 1.9, 'dark', 0, .5); P.append(bevel(o, .3))
    P += [slab(R(21, y, 39.6, y+h, .6), -1.8, d, 'paint', .5, .3) for y, h, d in ((-2, 16.6, -.2), (16.2, 10.4, .1), (28.2, 11.4, .35))]+[slab(R(x, 40, x+4, 45.4, .4), -1.7, .4, 'frame', .2, .12) for x in (21.4, 35)]+[slab(R(202, 9.4, 247, 12.4, .3), -2, -.4, 'frame', .3, .2)]
    o = plate('base', poly((-2, 80), (258, 80), (258, 130), (-2, 130)), B, .3, 'paint', .4); [hole(o, poly((x+6, 92.4), (x+112, 92.4), (x+118, 97), (x+118, 126), (x, 126), (x, 97)), 2.8, 'dark', .3, .8) for x in (4, 132)]; P.append(bevel(o, .3))
    for x in (4, 132):
        P += [lean(x+7, 98, x+109, 124.6, -.9, .2, 'paint', -2.8)]+[slab(R(x+a, 90.4, x+a+8, 101, .6), -2.6, .7, 'frame', .35, .2) for a in (13, 95)]+[slab(R(x+a, 99, x+a+3, 112, .4), -2.4, .4, 'frame', .25, .15) for a in (8.6, 105)]+[slab(R(x+111, 101, x+116, 124), -2.6, -.6, 'frame', .3, .2)]
    P += [cyl('eye', (-.35, *p2(x, 72)), X, 1.7, .7, 12, 'dark', 1.4) for x in (67, 130.6, 194)]; return done('skpanel25', P, 128, 64)

# ---- side of a server cabinet: cover with a round port, two boxes at its foot, 64 x 128 (tecserver1side)
def tecserver1side():
    scale(1, 128); B = -3.4; P = [ground(64, 128, 3.2), slab(R(-1, -1, 65, 6.8), B, 0, 'frame', .35, .22), slab(R(-1, 7.8, 65, 16.8), B, -.3, 'frame', .35, .22)]+[slab(R(x, 6, x+7.6, 7.6, .2), -.4, .25, 'dark', .1, .08) for x in (12, 44)]
    o = plate('cover', R(4, 18.4, 65, 103.4), B, 0, 'paint', .4); hole(o, regular(18.6, 86.4, 10.2, 28), 1.6, 'frame', 0, .9)
    [hole(o, R(6.2, y, 17, y+4.2, .3), .8, 'dark', 0, .2) for y in (28.6, 66)]; hole(o, R(6.4, 39.4, 12.6, 60.6, .3), .9, 'frame', 0, .3); hole(o, R(54.4, 73.6, 62.6, 84.2, .3), 1.1, 'dark', 0, .4); P.append(bevel(o, .28))
    P += [slab(R(11, y+.6, 14.4, y+3.6, .2), -.9, .3, 'frame', .15, .1) for y in (28.6, 66)]+[slab(R(16.4, 40.4, 65, 60.2, 2.2), -.1, .35, 'paint', .12, .1), slab(R(28, 50.6, 60, 58, .3), .3, .6, 'paint', .1, .08), slab(R(7.4, 41, 11.6, 59, .2), -1, -.2, 'frame', .2, .12), slab(R(48.4, 74, 51.6, 78, .2), -.1, .35, 'frame', .12, .08), slab(R(48.4, 79.4, 51.6, 83.4, .2), -.1, .35, 'dark', .12, .08), slab(R(55.4, 74.6, 60.6, 83.2, .3), -1.2, .1, 'frame', .2, .12)]
    P += [cyl('port', (-1.7, *p2(18.6, 86.4)), X, 7.2, 1.1, 24, 'frame', 6.4)]+rivets([(14, 90), (23.4, 90), (18.6, 80.6)], -.6, .8, .35, 8, 'steel')+rivets([(x, y) for x in (8, 29.2) for y in (77.6, 95.4)], 0, .8, .3, 6, 'frame')+rivets([(x, y) for x in (26, 42) for y in (24, 65)], 0, .75, .3, 6, 'frame')
    P += [slab(R(x, y, x+5.4, y+1.3, .1), -.1, .28, 'frame', .06, 0) for x, y in ((56, 23.4), (56, 66), (56, 91.6))]+[slab(R(-1, y, 2.6, y+4.4), B, -.8, 'frame', .2, .12) for y in (28.4, 66)]+[slab(R(-1, 20, 2.4, 102), B, -1.6, 'frame', .3, .2)]
    P += [slab(R(-1, 105.6, 31.4, 125.4), B, -.6, 'frame', .35, .22), slab(R(33.4, 105.6, 62.6, 129, 1), B, .7, 'frame', .8, .32), slab(R(42.6, 102.6, 55.6, 105, .2), -.4, .5, 'dark', .15, .1), slab(R(36.6, 111, 38.2, 122, .2), .6, 1.0, 'dark', .1, 0)]
    P += [slab(R(8+7.6*k+(3.8 if j % 2 else 0), 110+2.6*j, 10+7.6*k+(3.8 if j % 2 else 0), 111+2.6*j), -.7, -.44, 'steel', 0, 0) for j in range(5) for k in range(2 if j % 2 else 3)]+rivets([(x, y) for x in (45, 57) for y in (111.4, 117, 122.6)], .7, .75, .3, 6, 'steel'); return done('tecserver1side', P, 64, 128)

# ---- large base panel: sliding hatch, triangular lugs and a rail at the side, 128 x 128 (stepanel5a)
def stepanel5a():
    scale(1, 128); B = -4.4; P = [ground(128, 128, 4.2)]
    o = plate('ul', R(-1, -1, 62.6, 30.6), B, 0, 'paint', .5); hole(o, R(4.6, 6.6, 44.2, 24.4, 1), 1.9, 'dark', 0, .4); P += [bevel(o, .3), slab(R(25, 7.4, 43.4, 23.6, 1.6), -2, .1, 'frame', 1.0, .35), slab(R(6, 7.6, 18.6, 23.4), -2, -1.3, 'frame', .3, .2)]
    P += [slab(R(64.8, -1, 129, 30.6), B, -.5, 'paint', .4, .28), slab(R(69.6, 3.6, 110.4, 27, .6), -.6, .15, 'paint', .4, .25), slab(R(83.6, 8, 103.4, 23.4, 2), .05, .5, 'frame', .15, .1), slab(R(111.4, 1, 114.8, 24, .3), -.6, .1, 'frame', .2, .12), slab(R(116, 5.4, 129, 26, .3), -.6, .4, 'frame', .4, .25), pp(-.6, ((64, 8), (66.6, 10), (66.6, 22), (64, 24.6)), .3, 'frame', .3, .2)]
    P += [slab(R(x, y, x+8.4, y+2, .2), -.4, .5, 'frame', .15, .1) for x in (100.6,) for y in (3.6, 25.6)]+[slab(R(83, y, 86, y+1.4), 0, .5, 'dark', .1, 0) for y in (3, 27)]
    o = plate('left', R(-1, 32.6, 59.4, 129), B, 0, 'paint', 1.0); hole(o, R(-3, 63, 41, 94.6), 2.2, 'dark', 0, .4); hole(o, R(25.4, 36.4, 43.6, 41.6, .3), .8, 'dark', 0, .2); hole(o, R(25.4, 118.4, 43.6, 123.8, .3), .8, 'dark', 0, .2); P.append(bevel(o, .3))
    P += [slab(R(11, 64, 38.6, 93.6, .4), -2.4, .5, 'frame', .9, .35), slab(R(35.4, 72.6, 38, 82.4, .2), .1, .9, 'dark', .2, .12), slab(R(3, 67, 8, 89, .3), -2.4, -.6, 'frame', .35, .2)]+[slab(R(24, y, 32, y+2.4, .2), -.3, .8, 'frame', .2, .12) for y in (60.6, 95)]+[slab(R(30.6, y, 42.8, y+4, .2), -.9, -.1, 'frame', .2, .12) for y in (37, 119)]
    P += [slab(R(26, y, 43.6, y+3.6, .5), -.1, .3, 'accent', .1, .08) for y in (43, 114)]+[slab(R(51, y, 55.6, y+1.2, .1), -.1, .4, 'frame', .08, 0) for y in (44, 66, 88, 112)]+[slab(R(3, y, 5, y+4, .1), -.1, .35, 'frame', .08, 0) for y in (54, 102.6)]
    P += [slab(R(61.6, 32.6, 98.6, 129), B, 0, 'paint', .8, .32)]+[slab(R(60.4, y, 63.8, y+h, .2), -1.2, .5, 'dark', .3, .15) for y, h in ((53, 6.8), (70.6, 14.6), (99.4, 6.8))]
    for y, s in ((41.4, 1), (118, -1)):
        q = [(68.4, y-5), (87, y-5), (78.4, y+5), (68.4, y+5)] if s > 0 else [(68.4, y-5), (78.4, y-5), (87, y+5), (68.4, y+5)]; P += [pp(-.2, q, .6, 'frame', .4, .22), cyl('disc', (.5, *p2(73.6, y)), X, 3.6, .5, 14, 'frame', 3.0)]+[beam((71.4, y-1.4*s), (75.8, y+1.4*s), .8, .9, 1.2, 'dark', .05)]
    P += [slab(R(69, y, 72.4, y+9, .2), -.2, .35, 'frame', .15, .1) for y in (52, 99)]+rivets([(x, y) for x, y in ((87.4, 42), (87.4, 46), (83.6, 46), (87.4, 113.6), (83.6, 113.6), (87.4, 118))], 0, .7, .25, 6, 'frame')
    P += [slab(R(100, 37, 102.4, 122), B, -1.4, 'frame', .3, .2), slab(R(106.8, 38, 108.6, 122, .2), -3.4, .2, 'dark', .25, .15), slab(R(103, 38, 113, 122), B, -2.8, 'frame', .3, .2), slab(R(102.4, 73, 105.6, 84.4, .3), -3, .1, 'frame', .25, .15)]+[slab(R(101, y, 111.6, y+5.6, .6), B, .6, 'dark', .5, .28) for y in (33, 122)]
    P += [slab(R(115.4, 33, 129, 42.6, .4), B, .4, 'frame', .5, .28), slab(R(115.4, 44.4, 129, 115), B, 0, 'frame', .5, .3), slab(R(115.4, 116.6, 129, 126.4, .4), B, .4, 'frame', .5, .28)]+rivets([(122, 15.6), (122, 49.6), (122, 110.4)], .1, .9, .5, 8, 'steel'); return done('stepanel5a', P, 128, 128)

# ---- four stacked drawers beside a yellow toothed bar and a hatch, 128 x 128 (stepanel5b)
def stepanel5b():
    scale(1, 128); B = -5; P = [ground(128, 128, 4.8)]
    P += [slab(R(-1, -1, 62.8, 5.8), B, -.5, 'paint', .4, .28), slab(R(64.6, -1, 129, 5.8), B, -.5, 'paint', .4, .28), slab(R(-1, 25.4, 62.8, 30.6), B, -.4, 'paint', .4, .28), slab(R(64.6, 25.4, 129, 30.6), B, -.4, 'paint', .4, .28)]
    P += [pp(-.6, q, .5, 'paint', .3, .2) for q in (((14, -1), (30, -1), (28, 2.6), (16, 2.6)), ((82, -1), (110, -1), (108, 2.6), (84, 2.6)), ((16, 28), (28, 28), (30, 31.8), (14, 31.8)), ((50, 28), (61, 28), (62.6, 31.8), (48, 31.8)), ((84, 28), (108, 28), (111, 31.8), (81, 31.8)))]
    o = plate('a', R(-1, 7.4, 36.4, 24.2), B, 0, 'paint', .4); hole(o, R(4.4, 9.8, 33.6, 21.8, .3), 1.8, 'rubber', 0, .3); P += [bevel(o, .28)]+[slab(R(7, y, 31, y+1.4), -1.9, -.4, 'frame', .2, .1) for y in (10.6, 19.6)]
    P += [slab(R(37.6, 7.4, 51, 24.2), B, -.3, 'paint', .35, .25), slab(R(52, 8, 63, 23.4, 1.4), B, .6, 'frame', .8, .32)]; o = plate('b', R(65, 7.4, 129, 24.2), B, -.3, 'paint', .4); hole(o, R(77, 8.6, 122.6, 22.8, .4), 1.9, 'dark', -.3, .4); P += [bevel(o, .28), slab(R(87, 10.4, 119, 21.4, .8), -2.4, -.5, 'frame', .6, .3)]+rivets([(x, y) for x in (112, 116.2) for y in (13.8, 18.2)], -.5, .75, .3, 6, 'steel')
    for k in range(4):   # the drawers: a tray with a raised latch
        y = 32.6+23.7*k; o = plate('tray', R(5, y, 38.6, y+22.7, 1.4), B, 0, 'frame', .5); hole(o, R(7.4, y+2.2, 36.4, y+20.4, 1.2), 1.6, 'frame', 0, .9); P += [bevel(o, .3), slab(R(13.6, y-.4, 30.4, y+19, 1), -1.8, -.4, 'frame', .8, .3), slab(R(15.4, y+9.6, 28.6, y+18.4, 1.4), -.6, .4, 'frame', .8, .3), cyl('knob', (.3, *p2(22, y+14)), X, 2.3, .6, 12, 'steel', 1.8), slab(R(18.6, y+5.6, 25.4, y+8.2, .3), -.6, .1, 'frame', .15, .1), slab(R(14.6, y+20, 29.4, y+22.4, .3), -1.6, .5, 'frame', .3, .2), slab(R(-1, y+1, 3.4, y+21.6), B, -1.0, 'frame', .35, .22)]
    y = lambda k: 44+23.7*k; o = plate('bar', R(45, 32.4, 62.8, 129), B, 0, 'paint', .5)
    for k in range(4): hole(o, regular(54.4, y(k), 4.3, 18), 1.5, 'dark', 0, .5); hole(o, R(48.8, y(k)-1, 60, y(k)+1, .2), .7, 'dark', 0, .1)
    P.append(bevel(o, .3)); P += [cyl('hub', (-1.6, *p2(54.4, y(k))), X, 2.7, 1.3, 14, 'frame', 2.3) for k in range(4)]+[slab(R(40.4, 31.4 if k < 0 else y(k)+5.6, 46, 38 if k < 0 else y(k)+17.4), B, 0, 'paint', .4, .28) for k in range(-1, 4)]+[slab(R(40.2, y(k)-5.4, 44, y(k)+4.8, .3), B, -1.4, 'frame', .35, .2) for k in range(4)]+[slab(R(49, 32, 59.4, 37.6, .3), -.2, .7, 'dark', .3, .18), slab(R(50, 124.6, 59, 129), -.2, .4, 'dark', .2, .12)]
    P += [pp(B, ((64.8, 32.4), (71.4, 32.4), (71.4, 62.6), (64.8, 69)), -.9, 'dark', .4, .25), slab(R(65.6, 46, 70, 51, .3), -1, -.3, 'frame', .2, .12), slab(R(65.4, 40, 70.4, 44), -1, -.5, 'frame', .2, .12), slab(R(65.4, 53, 70.4, 59), -1, -.5, 'frame', .2, .12)]
    P += [pp(B, ((72.8, 32.4), (129, 32.4), (129, 62.8), (72.8, 62.8)), 0, 'paint', .45, .3), slab(R(110.4, 41.4, 119.4, 55.4, .3), -.2, .6, 'frame', .35, .2), slab(R(123.6, 41, 129, 55.6), -.2, .5, 'frame', .3, .2)]+[slab(R(110.6, y0, 119, y0+1.8, .2), -.1, .35, 'frame', .1, .08) for y0 in (34.6, 60)]+rivets([(x, y0) for x in (78.6, 85) for y0 in (39.4, 47.4, 55.4)], 0, .75, .3, 6, 'frame')
    o = plate('low', poly((72.6, 64.4), (129, 64.4), (129, 129), (64.8, 129), (64.8, 71.8)), B, 0, 'paint', .45); hole(o, R(80, 72.4, 110, 110, .6), 2.2, 'dark', 0, .7); hole(o, R(80, 111.4, 110, 118, .4), 1.0, 'dark', 0, .2); [hole(o, R(64, y0, 72, y0+4, .2), 1.2, 'dark', 0, .3) for y0 in (79.4, 108.4)]; P.append(bevel(o, .3))
    P += [slab(R(87.6, 73.6, 108.6, 108.8, .6), -2.4, .2, 'frame', .8, .32), slab(R(92.4, 80, 102, 103.4, .4), .1, .6, 'frame', .25, .15), slab(R(105, 80, 106.4, 103.4, .2), .1, .5, 'frame', .1, .08), slab(R(98.4, 72.6, 104.4, 74.8, .2), -.2, .8, 'dark', .2, .12), slab(R(98.4, 107.4, 104.4, 109.6, .2), -.2, .8, 'dark', .2, .12), slab(R(88, 64, 103.4, 67.4, .3), -.2, .5, 'frame', .25, .15), slab(R(124.6, 80, 129, 109, 1), -.2, .7, 'frame', .5, .28)]
    P += [cyl('dial', (-1.1, *p2(x, 114.8)), X, 2.1, .9, 12, 'frame', 1.7) for x in (96.4, 104.4)]+[slab(R(81.4, 112.8, 86.4, 116.8, .2), -1.1, -.3, 'frame', .15, .1)]+rivets([(90.4, y0) for y0 in (77, 105)], .2, .7, .3, 6, 'steel')+[beam(a, b, 1.2, -.1, .4, 'frame', .1) for a, b in (((120, 71), (125, 66.6)), ((120, 120), (125, 124.4)))]; return done('stepanel5b', P, 128, 128)

def sopanel15b():   # narrow strip with a clasp and a sunken bolt at its foot, 8 x 128
    scale(1, 128); B = -3; P = [ground(8, 128, 2.8), slab(R(.3, -1, 7.7, 14.6), B, -.4, 'frame', .35, .22), slab(R(.3, 15.8, 7.7, 92), B, 0, 'paint', .4, .25), slab(R(.6, 68.4, 7.4, 71.4, .3), -.2, .55, 'steel', .25, .15), slab(R(1.4, 4.4, 6.6, 6.4, .2), -.6, .1, 'frame', .15, .1)]
    P += [slab(R(.3, 93.4, 7.7, 104, .5), B, .4, 'steel', .5, .28), slab(R(.2, 105, 1.4, 129), B, -.2, 'frame', .2, .12), slab(R(6.6, 105, 7.8, 129), B, -.2, 'frame', .2, .12), slab(R(2.3, 109, 5.7, 126, .5), B, -.4, 'steel', .5, .25), slab(R(1.6, 105, 6.4, 107.6, .3), B, -1.0, 'dark', .2, .12)]
    P += [slab(R(x, y, x+1, y+2.2, .1), -.1, .35, 'frame', .08, 0) for x in (1.2, 5.8) for y in (77.6, 88)]+[slab(R(x, y, x+.9, y+2.2, .1), .3, .65, 'frame', .08, 0) for x in (1.2, 5.9) for y in (96.4, 100)]+rivets([(x, 1.6) for x in (1.6, 6.4)], -.4, .5, .22, 6, 'steel'); return done('sopanel15b', P, 8, 128)

# ---- drawers of different height with handles, a studded tray, 128 x 128 (mcityb20)
def mcityb20():
    scale(1, 128); B = -4; P = [ground(128, 128, 3.8)]+[slab(R(x, -1, x+3.4, 129), B, -.4, 'frame', .35, .22) for x in (-.6, 125.2)]
    def board(y0, y1, slots=(), t=0, c=0):
        o = plate('board', R(4, y0, 124, y1, c), B, t, 'paint', .45)
        for s in slots: hole(o, R(*s, .3), 1.3, 'rubber', t, .5)
        P.append(bevel(o, .3))
    board(-1, 15.4, ((52.6, 8.8, 75.4, 14),)); board(16.6, 31, (), -.3)
    board(32, 47, ((52.6, 41.4, 75.4, 45.6),)); board(48.4, 63.4, (), .3, 2); board(64.8, 95.4, ((16.6, 80.6, 112, 93.4),), .3, 2); board(96.4, 111, (), 0); board(112, 123.6, (), -.3); P.append(slab(R(4, 124.6, 124, 131), B, -1.4, 'frame', .35, .22))
    P += [slab(R(10+8*k+(4 if j == 1 else 0), y, 12.6+8*k+(4 if j == 1 else 0), y+1), -.4, -.06, 'dark', 0, 0) for j, y in enumerate((20.8, 23.8, 26.8)) for k in range(14 if j != 1 else 13)]
    P += [slab(R(17, y, 31, y+4.6, .5), -.6, .75, 'frame', .45, .26) for y in (30, 46.6, 62)]+[slab(R(96.6, y, 111, y+4.6, .5), -.6, .75, 'frame', .45, .26) for y in (30, 46.6, 62)]
    P += [slab(R(17.6, 81.4, 111, 92.6, .3), -1.1, -.6, 'frame', .2, .12)]+rivets([(20.6+7.8*k+(3.9 if j % 2 else 0), 83+2.7*j) for j in range(4) for k in range(12 if not j % 2 else 11)], -.6, .8, .35, 6, 'steel')
    P += [slab(R(x-3, 79.6, x+3, 85.6, .3), .2, .6, 'frame', .12, .1) for x in (11.8, 116.4)]+[beam(a, b, 1.2, .5, .85, 'dark', .06) for a, b in (((10, 81), (13.6, 84.4)), ((114.6, 84.4), (118.2, 81)))]+[slab(R(34, 73.4, 95, 78.6, .3), .2, .55, 'frame', .12, .1), slab(R(34, 56, 95, 62, .3), .2, .5, 'paint', .08, 0)]
    P += rivets([(x, y) for x in (8.4, 119.6) for y in (52, 60.4, 68, 91.6)], .3, .95, .35, 8, 'frame')+rivets([(x, 104) for x in (16, 64, 112)], 0, .95, .35, 8, 'frame')+[slab(R(x, 120.4, x+2.6, 121.4), -.4, 0, 'dark', 0, 0) for x in (15, 38.6, 63, 87, 111)]+[slab(R(x, 8, x+1.4, 13.4, .1), -.1, .35, 'dark', .08, 0) for x in (6.4, 120.4)]+[slab(R(x, 38.4, x+1.8, 45, .1), -.1, .35, 'dark', .08, 0) for x in (5.6, 120.4)]; return done('mcityb20', P, 128, 128)

def studs(B, x0, x1):   # rows of small studs on a sunken strip
    return [slab(R(x0, 60.6, x1, 72), B, -1.0, 'frame', .3, .2)]+rivets([(x0+4+7.9*k+(3.95 if j % 2 else 0), 63+2.6*j) for j in range(4) for k in range(int((x1-x0-7)//7.9)+1) if x0+4+7.9*k+(3.95 if j % 2 else 0) < x1-1.4], -1.0, .85, .5, 6, 'steel')

# ---- curved shield over a studded strip and a dark locker, 64 x 128 (sopanel2b5)
def sopanel2b5():
    scale(1, 128); B = -5; P = [ground(64, 128, 4.8), fold(-1, 65, [(-1, -2), (3, -1.6), (4, -3)], 'frame', B)]
    q = [(6, 2.4), (58, 2.4), (62, 6), (62, 54), (58, 57.6), (6, 57.6), (2, 54), (2, 6)]; P += [pp(B, q, -.6, 'paint', 1.4, .35), pp(-1, ((12, 5), (52, 5), (56, 8), (56, 50), (48, 54.6), (16, 54.6), (8, 50), (8, 8)), .5, 'paint', 1.6, .4)]
    P += [slab(R(20.4, 50.4, 43.6, 52, .2), .3, .8, 'dark', .1, .08), pp(-.8, ((16, 57.6), (19, 54.4), (45, 54.4), (48, 57.6)), .7, 'paint', .3, .2)]+[slab(R(x, 51.6, x+1.2, 54.6, .1), -.2, .5, 'dark', .1, 0) for x in (6.4, 56.4)]+[slab(R(x, 4, x+2.6, 5.4, .1), -.2, .2, 'dark', .1, 0) for x in (8.6, 53)]
    P += studs(B, 8.6, 55)+[slab(R(x0, 59.4, x1, 73), B, -.2, 'paint', .35, .25) for x0, x1 in ((-1, 7.4), (56.2, 65))]
    P += [fold(-1, 65, [(73.4, .3), (75, .6), (77, -.1)], 'paint', B), slab(R(1.2, 77.4, 62.8, 122.6), B, 0, 'paint', .45, .3), slab(R(-1, 90, 65, 95.4), B, .22, 'paint', .12, .1), slab(R(-1, 124, 65, 129), B, .3, 'steel', .4, .25)]
    o = slab(R(8.2, 108.6, 55.2, 121, .5), -.2, .5, 'frame', .4, .25); P += [o]+[slab(R(x, 107.4, x+8, 110, .2), .1, .9, 'steel', .2, .12) for x in (18, 40)]+[beam(a, b, 1.3, .4, .8, 'dark', .08) for a, b in (((12, 112), (15.4, 116)), ((51.4, 112), (48, 116)))]
    P += rivets([(x, y) for x in (3.4, 60.4) for y in (80, 119.4)]+[(3.4, 69.4), (60.4, 69.4)], 0, 1.05, .4, 8, 'frame')+[slab(R(x, 98+4*k, x+2.4, 100+4*k), B, -.3, 'frame', .15, 0) for x in (-.6, 62.4) for k in range(4)]; return done('sopanel2b5', P, 64, 128)

# ---- three drawers over a studded strip, two lockers and a box between them, 128 x 128 (sopanel2b4)
def sopanel2b4():
    scale(1, 128); B = -5; P = [ground(128, 128, 4.8)]
    for y in (.8, 20.4, 39.4):
        o = plate('drawer', poly((5, y), (123, y), (126, y+2.4), (126, y+14), (122, y+18), (6, y+18), (2, y+14), (2, y+2.4)), B, 0, 'paint', .9); hole(o, R(53, y+11, 75.6, y+16.4, .3), 1.5, 'frame', 0, .4); P.append(bevel(o, .32)); P += [slab(R(56.6, y+13.6, 72, y+16, .2), -1.6, -.1, 'frame', .3, .18)]+[slab(R(x, y+14.4, x+8, y+15.8, .2), -.1, .4, 'frame', .12, .08) for x in (6, 114)]
    P += studs(B, 9, 119.4)+[slab(R(x0, 59.4, x1, 73), B, -.3, 'paint', .35, .25) for x0, x1 in ((-1, 7.6), (120.6, 129))]
    P += [slab(R(x0, 74.4, x1, 122.8), B, 0, 'paint', .5, .32) for x0, x1 in ((-1, 36.4), (91.4, 129))]+[slab(R(x0, 90, x1, 95), -.1, .22, 'paint', .1, .08) for x0, x1 in ((-1, 36), (92, 129))]
    P += [slab(R(40.4, 76, 87.4, 106), B, -.9, 'paint', .4, .28), slab(R(40.4, 107.6, 87.4, 122.8), B, .3, 'frame', .5, .3), slab(R(56.4, 106.4, 71.6, 110.6, .3), .1, .9, 'frame', .35, .2)]+[slab(R(x, 78.6, x+8.4, 80.4, .2), -1, -.4, 'dark', .12, .08) for x in (42.6, 76.4)]
    P += [slab(R(42.4+10.2*k+(5.1 if j % 2 else 0), 112.4+3*j, 45+10.2*k+(5.1 if j % 2 else 0), 113.4+3*j), .2, .45, 'dark', 0, 0) for j in range(3) for k in range(4 if j % 2 else 5)]
    P += [slab(R(-1, 124.2, 129, 131), B, .3, 'steel', .4, .25)]+rivets([(x, y) for x in (3.6, 34, 93.6, 124.4) for y in (78, 119.4)]+[(3.6, 69.4), (124.4, 69.4)], 0, 1.05, .4, 8, 'frame')+[slab(R(x, 117.4, x+w, 120.4, .2), -.1, .3, 'frame', .1, .08) for x, w in ((8, 17), (98, 21))]; return done('sopanel2b4', P, 128, 128)

# ---- oval louvred hatch with two clamps in a riveted plate, 64 x 128 (lfwall21)
def lfwall21():
    scale(1, 128); B = -6; P = [ground(64, 128, 5.8)]
    def oval(rx, y0, y1, n=10):   # half circles above and below, straight sides
        return ([p2(32+rx*math.cos(math.pi+math.pi*k/n), y0+rx+rx*math.sin(math.pi+math.pi*k/n)) for k in range(n+1)]+[p2(32+rx*math.cos(math.pi*k/n), y1-rx+rx*math.sin(math.pi*k/n)) for k in range(n+1)])[::-1]
    o = plate('plate', R(.6, .6, 63.4, 127.4), B, -.4, 'paint', .4); hole(o, oval(23, 11, 119), 5, 'dark', -.4, .4); P.append(bevel(o, .28))
    o = plate('ring', oval(24.6, 9.8, 120.4), -2, 1.2, 'frame', 1.6); hole(o, oval(17, 17.6, 113), 6, 'rubber', 1.2, 1.4); P.append(bevel(o, .35))
    for k in range(16):   # slats follow the oval
        y = 20.6+5.75*k; ym = y+2.4; r = 17; d = max(0, 34.6-ym, ym-96); h = math.sqrt(max(0, r*r-min(d, r)**2))
        if h > 4: P.append(lean(32-h-.6, y, 32+h+.6, y+5.1, -3.2, -.7, 'frame', -5))
    P += [cyl('boss', (.6, *p2(32, 16.6)), X, 4.6, 1.2, 18, 'frame', 3.8), cyl('nut', (1.7, *p2(32, 16.6)), X, 2.2, .7, 6, 'steel', 1.8)]
    for y in (42, 89): P += [slab(R(51, y-5, 61.6, y+5.4, .6), -1, 1.9, 'frame', .6, .32), slab(R(53, y-2.4, 57.4, y+2.4, .4), 1.7, 2.5, 'frame', .35, .2), slab(R(57.6, y-4, 60, y+4.4, .3), 1.7, 2.2, 'dark', .15, .1)]
    P += [slab(R(9, y, 15, y+2, .3), 0, 1.5, 'frame', .2, .15) for y in (35, 54, 76, 94)]+rivets([(x, y) for x in (11.6, 52.8) for y in (66,)]+[(32, 117)], 1.0, 1.2, .5, 8, 'steel')+[pp(-1, ((13, 68), (16.6, 71), (16.6, 77), (13, 80)), 1.5, 'frame', .3, .2)]
    P += [slab(R(x, 1.6, x+w, y1, .3), -.6, .3, 'paint', .35, .22) for x, w, y1 in ((2, 16, 6.8), (46, 16, 6.8), (26.6, 10.8, 4.6))]+[pp(-.6, q, .5, 'frame', .35, .22) for q in (((8, 15.6), (14.6, 10), (17, 13), (10.4, 18.6)), ((49.4, 10), (56, 15.6), (53.6, 18.6), (47, 13)))]
    P += [slab(R(x, 114, x+6.6, 121.6, .3), -.6, .4, 'frame', .35, .2) for x in (5.6, 51.8)]+[slab(R(x, 2.6, x+4, 7.6, .2), .1, .6, 'frame', .2, .12) for x in (9, 51)]+rivets([(x, y) for x in (3.6, 60.4) for y in (26, 104, 124)], -.4, .8, .3, 6, 'frame'); return done('lfwall21', P, 64, 128)

def skpanel5():   # tray with studs between clips, 32 x 64
    scale(2, 64); B = -3.4; P = [ground(64, 128, 3.2)]; o = plate('rim', R(.8, .8, 63.2, 127.2, 3), B, 0, 'paint', .45); hole(o, poly((8, 8.4), (13, 11.6), (51, 11.6), (56, 8.4), (56, 118), (51, 115.4), (13, 115.4), (8, 118)), 2.2, 'paint', 0, .8); P.append(bevel(o, .28))
    P += [slab(R(21, y0, 43.6, y1, .5), -.8, .6, 'frame', .4, .25) for y0, y1 in ((-2, 5.8), (121.6, 130))]+[slab(R(21, y0, 43.6, y0+3.2, .4), -2.4, .3, 'frame', .3, .2) for y0 in (9.8, 113.6)]+[slab(R(x, y, x+6, y+11.6, .4), B, .5, 'frame', .4, .22) for x in (-1.6, 59.6) for y in (44, 71.6)]
    P += rivets([(x, y) for x in (16, 32, 47.6) for y in (15.6, 31.4, 95, 111)]+[(x, y) for x in (24, 40) for y in (23.4, 39.4, 87.4, 103)], -2.2, .8, .4, 8, 'frame')+[slab(R(x, y, x+13, y+1.6, .2), -.1, .35, 'dark', .1, 0) for x in (8, 42.6) for y in (3.6, 122.6)]; return done('skpanel5', P, 32, 64)

# ---- plain plinth with ten slits over two ledges and a row of teeth, 128 x 128 (reactorwall1a3)
def reactorwall1a3():
    scale(1, 128); B = -4.4; o = plate('wall', R(-1, 6.4, 129, 103.4), B, 0, 'paint', .4)
    for k in range(10): x = 13+12.75*k; hole(o, R(x-.7, 79, x+.7, 97, .1), 1.5, 'dark', 0, .3); hole(o, R(x-1.2, 96.4, x+1.2, 101.8, .2), 2.0, 'rubber', 0, .4)
    P = [ground(128, 128, 4.2), slab(R(-1, -1, 129, 3.6), B, .4, 'frame', .5, .3), slab(R(-1, 4.4, 129, 5.6), B, -.9, 'frame', .2, .1), bevel(o, .28)]
    P += [fold(-1, 129, [(104.2, -.2), (105, .7), (107.6, .9), (108.4, .2)], 'frame', B), fold(-1, 129, [(109, -.6), (110, .1), (112, .1), (112.6, -.6)], 'frame', B), slab(R(-1, 113, 129, 117.8), B, -1.6, 'dark', .1, 0)]+[slab(R(4.92*k-1.5, 113, 4.92*k+1.5, 117.4), -1.8, .1, 'frame', .35, .2) for k in range(27)]
    P += [fold(-1, 129, [(118.4, -.5), (119.6, .2), (123.4, .4), (125.4, -.3)], 'frame', B), slab(R(-1, 126, 129, 131), B, -.5, 'frame', .3, .2)]+[slab(R(.8, 72.6, 12.4, 76.8, .3), -.1, .22, 'frame', .08, 0)]+rivets([(x, y) for x in (6.4, 121.6) for y in (12, 70)], 0, .85, .3, 8, 'frame'); return done('reactorwall1a3', P, 128, 128)

# ---- tread plate, a channel of clips and two bolted sheets, 64 x 128 (minwall3a)
def minwall3a():
    scale(1, 128); B = -4; P = [ground(64, 128, 3.8), slab(R(-1, -1, 14.6, 129), B, -.2, 'frame', .35, .25)]+[bevel(plate('stud', capsule(7.4, 7.6+16*k, 4.4, 1.15, -math.pi/4), -.3, .45, 'frame', .4), .15) for k in range(8)]
    P += [slab(R(15.6, -1, 17.6, 129), B, -.6, 'frame', .25, .15), slab(R(29.6, -1, 31.4, 129), B, -.8, 'frame', .25, .15), slab(R(17.6, -1, 29.6, 129), B, -2.8, 'frame', .2, .1)]
    for y0, y1, d in ((-1, 5.6, -.9), (6.8, 10.8, -.3), (28, 55, -.6), (58, 77, -.2), (80, 107, -.6), (109, 129, -1.0)): P.append(slab(R(19.6, y0, 28, y1, .3), B, d, 'frame', .5, .28))
    P += [slab(R(20.4, 12.4, 27.2, 22.6, .8), -3, .1, 'frame', .5, .28)]+[slab(R(21.8, y, 25.6, y+4.4, .3), -.8, .1, 'frame', .25, .15) for y in (30, 47.6, 83.6, 99.6)]+[slab(R(x, y, x+2.4, y+h, .2), -1, .35, 'frame', .25, .15) for x in (17, 28) for y, h in ((9, 8), (68, 4.6), (111, 9))]+[slab(R(20.6, 112, 22.6, 126), -1.1, -.4, 'dark', .1, 0), slab(R(25, 112, 27, 126), -1.1, -.4, 'dark', .1, 0)]
    P += [slab(R(33, .8, 63.4, 94.6), B, 0, 'paint', .45, .3), slab(R(33, 96.6, 63.4, 127.6), B, 0, 'paint', .45, .3)]+[pp(B, ((32, y0), (35.4, y0+3), (35.4, y1-3), (32, y1)), .5, 'frame', .35, .22) for y0, y1 in ((15, 79), (102, 121.4))]+rivets([(x, y) for x in (38.4, 58) for y in (6, 90, 100.6, 123.4)], 0, 1.15, .4, 8, 'frame'); return done('minwall3a', P, 64, 128)

def minwall3dcut():   # sheet with two notches and four sunken bolts, 64 x 32
    scale(4, 32); f = lambda x: 256-x; q = [(3, 4), (253, 4), (253, 26), (243, 34), (243, 93), (253, 101), (253, 124), (3, 124), (3, 101), (13, 93), (13, 34), (3, 26)]
    o = plate('sheet', poly(*q), -2.8, 0, 'paint', .5); at = [(x, y) for x in (24, 232) for y in (18.6, 110)]; [hole(o, regular(x, y, 5.4, 14), .7, 'frame', 0, .45) for x, y in at]
    return done('minwall3dcut', [ground(256, 128, 2.6), bevel(o, .28)]+[slab(R(x0, 36, x1, 91), -2.8, -1.2, 'frame', .3, .2) for x0, x1 in ((-6, 9), (247, 262))]+rivets(at, -.7, .8, .6, 6, 'steel'), 64, 32)

# ---- blue wall: long sheet, a post with a pale clasp, a bolted locker and a column of slats, 128 x 128 (gotbflat2)
def gotbflat2():
    scale(1, 128); B = -4.4; P = [ground(128, 128, 4.2)]; o = plate('sheet', R(3.4, .8, 78.4, 127.4), B, 0, 'paint', .5); hole(o, R(68, 34.6, 76.6, 91.6, .4), 1.6, 'frame', 0, .5); [hole(o, R(8.4, y, 17.4, y+2.8, .3), .8, 'dark', 0, .3) for y in (4.6, 121.8)]; P.append(bevel(o, .3))
    P += [lean(68.6, 36, 76, 51, -1.4, -.1, 'frame', -1.8), lean(68.6, 77, 76, 91, -.1, -1.4, 'frame', -1.8), slab(R(69, 52.4, 76, 76, .3), -1.8, .5, 'steel', .4, .25)]+[slab(R(73, y, 78.2, y+10.4, .3), -.2, .5, 'steel', .35, .22) for y in (12.8, 104.8)]
    P += [slab(R(-1, 46, 12.6, 82, 2), B, .5, 'steel', .5, .3), slab(R(8, 52, 9.4, 77, .2), .4, .8, 'frame', .12, .08)]+[slab(R(-1, y, 2.4, y+15), B, -.8, 'frame', .35, .22) for y in (18, 95)]+[beam(a, b, 1.2, -.1, .4, 'frame', .1) for a, b in (((64, 14), (68.4, 9.8)), ((64, 113.6), (68.4, 118)))]
    P += rivets([(x, y) for x, y in ((8, 25), (10.6, 27.4), (8, 29.6), (10.6, 31.4), (8, 32.6), (8, 95.6), (10.6, 97.6), (8, 99.4), (10.6, 101.2), (8, 103))], 0, .5, .25, 6, 'frame')
    P += [slab(R(x, -1, x+1.8, 129), B, .3, 'frame', .25, .15) for x in (79, 111)]+[slab(R(81.6, y0, 110.2, y1), B, d, 'paint', .5, .3) for y0, y1, d in ((-1, 30.6, 0), (33, 95, -.7), (97.4, 129, 0))]+[slab(R(81, y, 111, y+1.2), B, .2, 'frame', .2, .12) for y in (31.2, 95.6)]+[slab(R(90.4, y, 102, y+4.6, .3), -.4, .7, 'frame', .35, .22) for y in (27.6, 95.6)]
    P += rivets([(x, y) for x in (86, 105.4) for y in (6, 26.4, 101, 124)]+[(73.4, 6), (73.4, 124)], 0, 1.05, .4, 8, 'frame')+rivets([(x, y) for x in (86, 105.4) for y in (37.4, 90.4)], -.7, 1.05, .4, 8, 'frame')+[slab(R(x, y, x+1.8, y+6, .1), .2, .7, 'steel', .15, .1) for x in (79, 111) for y in (3, 57, 65, 119)]
    P += [slab(R(113.4, -1, 114.8, 129), B, .2, 'steel', .2, .12), slab(R(126.4, -1, 129, 129), B, .2, 'steel', .2, .12)]+[lean(114.6, .4+4.57*k, 126.8, 3.9+4.57*k, -.2, -2.6, 'steel', -4) for k in range(28)]; return done('gotbflat2', P, 128, 128)

def conpanel7a():   # front of a console, four narrow slots, 64 x 32
    scale(4, 32); o = plate('front', R(2.4, 3, 253.6, 125, 1.6), -2.6, 0, 'paint', .4); [hole(o, R(x, y, x+29, y+6.4, 1), .8, 'dark', 0, .3) for x in (16.6, 210) for y in (12.4, 108.4)]
    return done('conpanel7a', [ground(256, 128, 2.4), bevel(o, .28)]+[slab(R(x, y+1.2, x+12, y+5.2, .5), -.9, .15, 'frame', .15, .1) for x in (31, 212) for y in (12.4, 108.4)], 64, 32)

def mcityc15():   # narrow sheet between two rails, four small slots, 16 x 64
    scale(2, 64); o = plate('sheet', R(4.6, -2, 27.4, 130), -2.4, -.3, 'paint', .35); [hole(o, R(x, y, x+2.4, y+1.6), .7, 'dark', -.3, .1) for x in (6.6, 24.6) for y in (4, 67.4)]
    return done('mcityc15', [ground(32, 128, 2.2), bevel(o, .22)]+[slab(R(x, -2, x+4.4, 130), -2.4, .2, 'paint', .3, .22) for x in (-.8, 28.4)], 16, 64)

# ---- wall lamp: a glowing tube in a deep oval between two lids, 32 x 128 (stehalllight)
def stehalllight():
    scale(1, 128); B = -4; P = [ground(32, 128, 3.8), slab(R(-1, -1, 33, 129), B, -1.2, 'frame', .3, .2)]
    q = [(6, 3.4), (26, 3.4), (28, 6), (28, 40), (26.6, 42), (26.6, 86), (28, 88), (28, 121), (26, 123.6), (6, 123.6), (4, 121), (4, 88), (5.4, 86), (5.4, 42), (4, 40), (4, 6)]; o = plate('body', poly(*q), B, 0, 'paint', .8); hole(o, R(8.4, 33.4, 23.6, 95.4, 4.6), 2.8, 'frame', 0, 1.0); P.append(bevel(o, .3))
    P += [cyl('tube', (-1.5, *p2(16, 87)), Z, 1.5, 46, 14, 'lamp')]+[slab(R(12.4, y, 19.6, y+4.6, .5), -2.9, -.2, 'dark', .4, .22) for y in (37.4, 86.6)]+[slab(R(9.4, y, 22.6, y+19, .3), -.2, .6, 'paint', .45, .28) for y in (8, 100.6)]+[slab(R(12.4, y, 19.6, y+1.6, .2), .4, 1.0, 'dark', .15, .1) for y in (8.8, 117.2)]
    P += [slab(R(x, y, x+1.4, y+7.4, .2), -.2, .35, 'dark', .1, 0) for x in (5.4, 25.2) for y in (10, 111)]+[slab(R(x, y, x+2.4, y+42, .2), -1.4, -.4, 'frame', .3, .18) for x in (1.2, 28.4) for y in (43,)]+[slab(R(13, y, 19, y+2.6), -1.4, .1, 'dark', .2, .1) for y in (-.6, 125.6)]+rivets([(x, y) for x in (2.6, 29.4) for y in (4, 124)], -1.2, .6, .3, 6, 'steel'); return done('stehalllight', thin(P, 3.0, .38), 32, 128)
