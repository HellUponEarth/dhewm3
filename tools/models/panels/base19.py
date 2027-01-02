# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The walls of the nineteenth batch: more Mars City boards, a wall of pipes behind armour plates, a louvred hatch, a studded sill and two computer room posts.
Drawn like base9.py, x to the right and y down."""
import math
from base import *
from base5 import fold, capsule
from base6 import rivets
from base13 import pp
from base18 import pair
from walls import scale, tube

def foot(B):
    """the ledge with its gap and the kick board that Mars City's 64 unit walls share"""
    return [fold(-3, 67, [(80.2, -.4), (81, .3), (86, .3), (87.2, -.8)], 'paint', B), slab(R(-3, 87.4, 67, 90), B, -2, 'dark', .1, 0), slab(R(3, 87.8, 61, 88.8), -2.4, -1.1, 'frame', .15, .1), fold(-3, 67, [(120.4, -1.2), (121.4, -.2), (123, -.2), (123.8, -.8), (131, -.8)], 'frame', B)]+[slab(R(*q), B, .3, 'frame', .5, .3) for q in pair(64, -3, 122, 6.6, 127)]+rivets([(x, 125.6) for x in (16, 48)], -.8, .5, .3, 6, 'steel')

# ---- narrow board with a row of upright slots, 16 x 128 (mcityc26)
def mcityc26():
    scale(1, 128); B = -4; P = [ground(16, 128, 3)]; o = plate('upper', R(.6, -3, 15.4, 79.4), B, 0, 'paint', .4); [hole(o, R(9.8, y, 13.4, y+13), 1.8, 'dark', 0, .3) for y in (2.4, 18.4, 34.4, 50.4, 66)]; P.append(bevel(o, .25))
    o = plate('lower', R(.6, 80.2, 15.4, 119.4), B, 0, 'paint', .4); [hole(o, R(9.8, y, 13.4, y+13), 1.8, 'dark', 0, .3) for y in (82.4, 104.4)]; P.append(bevel(o, .25)); P += rivets([(x, y) for x in (9.6, 13.4) for y in (97.6, 101.8)]+[(8, y) for y in (6, 20, 36, 52, 68)], 0, .42, .25, 6, 'steel')
    P += [slab(R(10.4, y+1, 12.8, y+12), -2, -1.3, 'frame', .2, .1) for y in (2.4, 18.4, 34.4, 50.4, 66, 82.4, 104.4)]+[fold(-3, 19, [(120, -.8), (121, .3), (122.4, .3), (123.2, -.7), (131, -.7)], 'paint', B)]+[slab(R(x, 124, x+4, 125.2), -.8, -.2, 'steel', .15, .1) for x in (2, 10)]; return done('mcityc26', P, 16, 128)

# ---- armour boards over a bent run of pipes, a machine bay and a hatch, 128 x 128 (minwall9)
def minwall9():
    scale(1, 128); B = -8; P = [ground(128, 128, 6.6)]; s = lambda x0, y0, x1, y1, x, mat='frame', t=.3, w=.2: P.append(slab(R(x0, y0, x1, y1), B, x, mat, t, w)); q8 = lambda pts, x, mat='frame', t=.4, w=.24: P.append(pp(B, pts, x, mat, t, w))
    # upper left
    P.append(fold(-3, 51.6, [(-3, .2), (2, .2), (3.4, -.2), (11.4, -.2)], 'paint', B)); o = plate('inset', poly((-3, 11.8), (32, 11.8), (37.2, 17.4), (37.2, 24.6), (-3, 24.6)), B, .3, 'paint', .5); hole(o, R(-3, 14.4, 2.2, 23), 1.6, 'rubber', .3, .2); P.append(bevel(o, .3)); q8(((32.8, 11.6), (51.6, 11.6), (51.6, 24.6), (37.9, 24.6), (37.9, 17)), -.3, 'paint')
    P += rivets([(x, y) for y, xs in ((16.4, (8.4, 16.4, 24.4)), (21.2, (12, 20.4))) for x in xs], .3, .8, .4, 8, 'steel')
    # the two armour boards with the bent channel between them
    o = plate('board', poly((-3, 25.6), (51.6, 25.6), (73.6, 47.2), (91, 47.2), (92, 48.2), (92, 74.6), (91, 75.6), (62, 75.6), (40.8, 54), (-3, 54)), B, .2, 'paint', .7); hole(o, R(14.4, 27.2, 22.8, 37.4), .8, 'dark', .2, .1); hole(o, R(75, 53, 85.6, 55.8), 1, 'rubber', .2, .1); P.append(bevel(o, .4))
    P += [slab(R(15, 27.8, 22.2, 36.8), -.7, .1, 'paint', .4, .2), slab(R(16.8, 35.4, 20.4, 37), 0, .4, 'dark', .1, 0), slab(R(77.4, 53.4, 84.8, 55.4), -1, 0, 'steel', .15, .1), cyl('knob', (.1, *p2(58, 30)), X, 4, .9, 14, 'steel', 3.4), cyl('cap', (.9, *p2(58, 30)), X, 2, .5, 12, 'steel', 1.7)]
    P += [pp(0, ((-3, 49.8), (42.4, 49.8), (64, 71.6), (91.4, 71.6), (91.4, 75), (62.4, 75), (41, 53.4), (-3, 53.4)), .8, 'paint', .25, .2), slab(R(88, 50.6, 92.4, 58), 0, .9, 'steel', .3, .2)]
    o = plate('board', poly((-3, 73.6), (30.8, 73.6), (52.6, 95.6), (91, 95.6), (92, 96.6), (92, 124.6), (39.6, 124.6), (18.6, 103), (-3, 103)), B, .2, 'paint', .7); hole(o, capsule(33, 98.8, 9.4, 1.6, math.pi/4), 1.4, 'rubber', .2, .2); hole(o, R(75, 116, 85.6, 118.6), 1, 'rubber', .2, .1); P.append(bevel(o, .4))
    P += [pp(0, ((-3, 74.2), (30.6, 74.2), (52.4, 96.2), (91.4, 96.2), (91.4, 99.8), (51, 99.8), (29.2, 77.8), (-3, 77.8)), .8, 'paint', .25, .2), slab(R(77.4, 116.4, 84.8, 118.2), -1, 0, 'steel', .15, .1), cyl('knob', (.1, *p2(48.4, 113.8)), X, 4, .9, 14, 'steel', 3.4), cyl('cap', (.9, *p2(48.4, 113.8)), X, 1.8, .5, 12, 'steel', 1.5), slab(R(88, 113, 92.4, 121), 0, .9, 'steel', .3, .2)]
    P += rivets([(x, y) for x, y in ((38, 30), (38, 39), (55, 39), (65, 43), (65, 50), (8, 91.6), (60, 104), (66, 121))], .2, .5, .2, 6, 'steel')
    P += [tube([(-6, 57+4.6*k), (39.6-1.9*k, 57+4.6*k), (61.4-1.9*k, 78.6+4.6*k), (134, 78.6+4.6*k)], 2.05, -2.9, 'dark', 8, 3, 2) for k in range(4)]; s(-3, 54.4, 11, 73.2, -1.6)
    for q in ((11.2, 54, 17.2, 73.6), (21.4, 63, 24.8, 73.6), (64.4, 75.6, 68, 95.6), (74.2, 75.6, 77.6, 84), (79.8, 75.6, 83, 84), (88, 75.6, 91.4, 95.6)): s(*q, -.3, 'steel')
    P += [tube([(-6, y), (24, y), (40, y+16), (40, 140)], 2.3, -2.6, 'dark', 8, 3, 2) for y in (114.4, 122.6)]; s(13.8, 111.6, 22.4, 117.6, -.2, 'steel', .4, .3); s(13.8, 118.4, 22.4, 131, -.2, 'steel', .4, .3); s(40.4, 125, 45, 131, -.6, 'steel'); s(87, 125, 91.4, 131, -.6, 'steel')
    # the machine bay at the top
    P += [tube([(48, y), (134, y)], r, -3, 'dark', 10) for y, r in ((3.6, 3.2), (11.4, 2.6))]; s(56, -3, 61, 15.8, -.2, 'steel'); s(87, -3, 92, 15.8, -.2, 'steel'); s(72.6, 9, 81.4, 16.4, -.1, 'frame', .8, .5); s(74.4, 16.8, 81, 24, .1, 'steel', .6, .4)
    P += [tube([(77.6, 22), (77.6, 31), (93.8, 47), (93.8, 134)], 2.5, -2.6, 'dark', 10, 4, 3)]; q8(((78, 34.6), (82.4, 30.8), (87.6, 36.6), (83.2, 40.8)), .1, 'steel', .5, .35)
    q8(((57.6, 17.6), (72.6, 17.6), (72.6, 24.4), (60, 24.4), (57.6, 22)), -.8, 'frame'); s(61, 20, 69.6, 22, -.4, 'rubber', .1, 0); q8(((63, 26), (74, 26), (74, 31), (71, 34), (67.4, 32)), -2.6); P += [beam((65.6, 30.6), (68.4, 28), .9, -2.8, -2.2, 'rubber', 0), beam((70, 30.6), (72.8, 28), .9, -2.8, -2.2, 'rubber', 0)]
    q8(((69.6, 33.4), (73.4, 33.4), (77.6, 38.4), (77.6, 46.6), (74.4, 46.6), (69.6, 41.6)), -1.4); q8(((79.2, 38.4), (81.6, 38.4), (88, 45), (88, 46.6), (79.2, 46.6)), -1.6)
    o = plate('grille', poly((84, 19), (93.4, 19), (95, 20.6), (95, 34.4), (93.4, 36), (87.8, 36), (82.6, 30.6), (82.6, 20.4)), B, -.3, 'frame', .9); hole(o, R(86.6, 21.6, 92.6, 29.6), 1.6, 'rubber', -.3, .2); P += [bevel(o, .35)]+[slab(R(86.6, 22.6+2*k, 92.6, 23.5+2*k), -1.6, -.4, 'steel', .15, .1) for k in range(4)]
    # the column on the right: hatch, a round nosed board and a plate
    o = plate('column', R(96.6, -3, 127.4, 75.2), B, .2, 'paint', .5); hole(o, rounded(104.4, 11, 119.8, 66.8, 3), 1.6, 'frame', .2, .9); P += [bevel(o, .32)]+rivets([(x, y) for x in (101.8, 121.6) for y in (5.6, 71)], .2, 1.1, .5, 9, 'steel')
    P += [slab(R(107.4, 14.2, 116.8, 31.4), -1.5, -.5, 'paint', .3, .2), slab(R(108.4, 32, 115.8, 35.4), -1.5, -.7, 'steel', .2, .12), slab(R(107.8, 36, 116.4, 48.8), -1.5, -.8, 'paint', .15, .1), slab(R(107.4, 51.2, 117, 63.4), -1.5, -.6, 'frame', .3, .2), slab(R(110, 50.6, 114.6, 52.6), -.7, -.2, 'rubber', .1, .06), slab(R(110, 54, 114.4, 63), -.7, -.3, 'rubber', .1, 0), slab(R(110.4, 56, 114, 60), -.5, .2, 'steel', .3, .15)]
    P += [fold(96.6, 127.4, [(76, -1.4), (78, .1), (82, .9), (89, .9), (93.4, .1), (95.4, -1.4)], 'paint', B)]+rivets([(x, 83.4) for x in (104.4, 112.4, 120.8)]+[(x, 88) for x in (108.4, 116.6)], .9, .8, .35, 8, 'steel')
    P += [slab(R(96.6, 96.4, 127.4, 131), B, .1, 'paint', .5, .32), slab(R(107.4, 111.8, 117.2, 118.4), 0, .4, 'paint', .1, .06), slab(R(101.6, 120.6, 122.8, 131), 0, .9, 'paint', .5, .3)]; return done('minwall9', P, 128, 128, back=-9)

# ---- hatch with upright bars in a rusty frame over a grating, 64 x 64 (mchangar8)
def mchangar8():
    scale(2, 64); B = -7; P = [ground(64, 64, 5.6)]; o = plate('frame', R(1, -6, 127, 117.4), B, 0, 'paint', .6); hole(o, R(14, 20, 113, 101.6), 5, 'dark', 0, 2); [hole(o, r, 1.8, 'dark', 0, .3) for r in (rounded(55, -8, 73.6, 9.6, 3), rounded(55, 104.6, 73.6, 122, 3))]; P.append(bevel(o, .4))
    P += [slab(R(18.6+16*k, 18, 28+16*k, 104), -4.6, -1.3, 'accent', .5, .3) for k in range(6)]+[slab(R(11+16*k, 18, 17+16*k, 104), -4.8, -2.8, 'frame', .3, .15) for k in range(7)]
    P += [slab(R(*q), -.8, .8, 'steel', .4, .25) for q in pair(128, 6.8, 26.6, 15, 42.4)+pair(128, 6.8, 77.6, 15, 93.6)]+rivets([(x, 4) for x in (7, 50.6, 77.6, 121)]+[(7, 113), (121, 113)], 0, .55, .3, 8, 'steel')
    P += [slab(R(6, 118, 20.4, 121.6), B, .3, 'paint', .4, .25), slab(R(108, 118, 122.4, 121.6), B, .3, 'paint', .4, .25), slab(R(-6, 122.4, 134, 134), B, -3, 'frame', .2, .1)]+[slab(R(1.2+8*k, 121.4, 5.2+8*k, 134), B, -1.4, 'frame', .3, .18) for k in range(16)]; return done('mchangar8', P, 64, 64, back=-9)

# ---- narrow board with a tall double louvre, 16 x 128 (mcityc4)
def mcityc4():
    scale(1, 128); B = -4; P = [ground(16, 128, 3)]; o = plate('upper', R(.4, -3, 15.6, 79.4), B, 0, 'paint', .35); hole(o, R(1.8, 11.6, 14.2, 77.6), 2.4, 'rubber', 0, .2); P += [bevel(o, .22), slab(R(7.3, 11.6, 8.7, 77.6), -2.4, -.2, 'frame', .15, .1)]
    P += [fold(x, x+5.2, [(12+3.1*k, -2), (13.9+3.1*k, -.5), (14.4+3.1*k, -.8)], 'frame', -2.8) for x in (2, 8.8) for k in range(21)]
    P += [slab(R(.4, 80.2, 15.6, 119.4), B, 0, 'paint', .35, .22), slab(R(3.2, 81.6, 12.6, 84.8), -.1, .5, 'steel', .25, .15), slab(R(5.4, 82.4, 11.8, 84), .3, .65, 'dark', .1, .06), slab(R(3.8, 112.4, 12.4, 118), -.1, .35, 'paint', .1, .06), slab(R(6, 110.6, 10.4, 112), -.1, .4, 'steel', .15, .1)]
    P += [fold(-3, 19, [(120, -.8), (121, .3), (122.4, .3), (123.2, -.7), (131, -.7)], 'paint', B)]+[slab(R(*q), B, .2, 'paint', .4, .25) for q in pair(16, -3, 122.2, 3.8, 127.4)]; return done('mcityc4', P, 16, 128)

# ---- six cushioned plates round two striped ones, a vent below, 64 x 128 (mcityc31)
def mcityc31():
    scale(1, 128); B = -6; P = [ground(64, 128, 5)]; half = [(24, 5), (7.6, 5), (7.6, 23), (14.4, 23.6), (14.4, 30.8), (7.6, 31.4), (7.6, 48.6), (14.4, 49.6), (14.4, 57), (7.6, 57.8), (7.6, 75.4), (20.6, 75.4), (20.6, 79)]
    o = plate('frame', R(-3, -3, 67, 79.6), B, 0, 'paint', .4); hole(o, poly(*half, *[(64-x, y) for x, y in reversed(half)]), 4.6, 'dark', 0, .5); P.append(bevel(o, .3)); P += [fold(6, 58, [(y, -4), (y+2.6, -2.4), (y+5, -2.4), (y+8, -4)], 'dark', B+.4) for y in (22.6, 48.6)]+[slab(R(21, 36, 43, 44.6), B, -3, 'dark', .3, .15), slab(R(21.4, 74, 42.6, 79.4), B, -2.6, 'dark', .3, .15)]
    for x in (8.6, 40.4):
        P += [fold(x, x+15, [(y, -1.2), (y+3.2, .4), (y+12.6, .4), (y+15.8, -1.2)], 'paint', B) for y in (6.4, 32, 58.4)]+rivets([(x+a, y+b) for a in (2.8, 12.2) for y in (6.4, 32, 58.4) for b in (3.4, 12.6)], .25, .8, .4, 7, 'steel'); P.append(slab(R(x+5, 66, x+10.4, 70.8), .3, .8, 'accent', .2, .12))
    P += [fold(24.8, 39.2, [(6.4, -.8), (9.6, .8), (33.4, .8), (36.6, -.6)], 'paint', B), fold(24.8, 39.2, [(44, -.8), (47.2, .8), (70.8, .8), (74, -.6)], 'paint', B)]+rivets([(x, y) for x in (27.6, 36.4) for y in (11.4, 31, 49, 68.8)], .8, .45, .22, 6, 'steel')
    P += [slab(R(*q), 0, .5, 'steel', .2, .12) for q in pair(64, 24.8, .8, 31, 3.4)+pair(64, 6, 24.6, 7, 26.6)+pair(64, 11, 51.8, 12.6, 54)]+rivets([(x, y) for x in (2.4, 61.6) for y in (2.6, 77)], 0, .6, .35, 7, 'steel')+foot(B)+[slab(R(*q), .2, .6, 'steel', .15, .1) for q in pair(64, 7.4, 80.8, 12.8, 82.8)]
    P += [slab(R(*q), B, -.5, 'frame', .4, .25) for q in pair(64, -3, 90.4, 6, 120)]+[slab(R(6.6, 90.4, 57.4, 120), B, 0, 'paint', .4, .28)]; o = plate('vent', R(9.4, 93, 54.6, 103.4), -.6, .5, 'paint', .25); [hole(o, R(a, y, b, y+1.1), 1, 'rubber', .5, 0) for y in (95, 97.6, 100.2) for a, b in ((12, 15.4), (17, 20.4), (22, 31), (33, 42), (43.6, 47), (48.6, 52))]; P.append(bevel(o, .16))
    P += rivets([(x, y) for x in (16, 48) for y in (106.4, 116.6)], 0, .6, .3, 7, 'steel')+rivets([(x, y) for x in (24, 29.4, 35, 40.6) for y in (108.4, 112.8)]+[(x, 110.6) for x in (26.8, 32.2, 37.8)], 0, .7, .22, 6, 'paint'); return done('mcityc31', P, 64, 128)

# ---- two boards with a bent gap, a latch and the kick board, 64 x 128 (mcityc27)
def mcityc27():
    scale(1, 128); B = -5; P = [ground(64, 128, 3.6)]; o = plate('top', poly((-3, -3), (67, -3), (67, 24.4), (31, 24.4), (20, 29.4), (-3, 29.4)), B, .1, 'paint', .6); [hole(o, R(*q), .8, 'dark', .1, .1) for q in ((48, 10.8, 52.4, 12.8), (14.6, 10.8, 15.6, 12.6), (27.2, 10.8, 28.2, 12.6), (40.6, 10.8, 41.6, 12.6))]; P.append(bevel(o, .35))
    o = plate('lid', poly((12, 10), (43.6, 10), (43.6, 23.4), (30, 23.4), (21, 27.6), (12, 27.6)), 0, .55, 'paint', .25); [hole(o, R(*q), .9, 'dark', .55, .1) for q in ((14.6, 10.8, 15.6, 12.6), (27.2, 10.8, 28.2, 12.6), (40.4, 10.8, 41.4, 12.6))]; hole(o, capsule(20.4, 20.2, 6.2, 1.9, 0), .9, 'dark', .55, .2); P += [bevel(o, .2), plate('cover', capsule(18, 20.2, 3.6, 1.6, 0), -.3, .7, 'accent', .3), slab(R(13.4, 25, 17, 26.2), .45, .75, 'steel', .1, 0)]
    P += [slab(R(-3, 24, 67, 34), B, -2.4, 'dark', 0, 0), beam((-3, 30.6), (20.6, 30.6), .9, -2.6, -1.2, 'frame', .1), beam((20.4, 30.6), (31.6, 26.2), .9, -2.6, -1.2, 'frame', .1), beam((31.4, 26.2), (67, 26.2), .9, -2.6, -1.2, 'frame', .1), slab(R(35.4, 25.4, 42, 27.2), -2, -.6, 'steel', .2, .12)]
    P.append(pp(B, ((-3, 32), (21, 32), (32.4, 28), (67, 28), (67, 79.4), (-3, 79.4)), -.1, 'paint', .5, .3)); o = plate('field', poly((3.4, 36), (34, 36), (42, 33.4), (67, 33.4), (67, 76.4), (6.4, 76.4), (3.4, 73.4)), -.6, .4, 'paint', .9); hole(o, R(59.2, 70.2, 61.8, 72.2), .8, 'dark', .4, .1); hole(o, R(61, 35, 62, 37), .8, 'dark', .4, .1); P += [bevel(o, .32), slab(R(14.4, 55, 67, 66), .3, .6, 'paint', .12, .08)]
    P += rivets([(x, 38.4) for x in (8.8, 18.8, 28.6)]+[(x, 43.4) for x in (13.8, 23.8)], .4, .8, .35, 8, 'steel')+[slab(R(28.4, 70.6, 34.8, 82.8), .2, 1.2, 'steel', .35, .22), slab(R(30, 72, 33, 73), 1, 1.35, 'dark', .1, 0)]+foot(B)
    o = plate('low', R(8, 90.4, 67, 120), B, .1, 'paint', .4); [hole(o, R(*q), .7, 'dark', .1, .1) for q in ((11.4, 93.4, 17.6, 95.8), (11.4, 114.8, 17.6, 118.2))]; P += [bevel(o, .28), slab(R(-3, 90.4, 7.2, 120), B, -.3, 'paint', .4, .25), slab(R(20.6, 93.2, 42.4, 98.6), 0, .4, 'paint', .1, .06), slab(R(28.4, 108.8, 35.2, 117.4), 0, .4, 'paint', .1, .06)]+[slab(R(50.4, y, 56.4, y+2.2), 0, .45, 'paint', .12, .08) for y in (92.8, 116.8)]
    P += rivets([(47, 106.4), (47, 116.6), (20.6, 110.6), (45, 110.6)], .1, .55, .28, 7, 'steel'); return done('mcityc27', P, 64, 128)

# ---- cargo door with a cross brace between two posts, 128 x 64 (mcityb23)
def mcityb23():
    scale(2, 64); B = -7; P = [ground(128, 64, 5.6)]
    for q in pair(256, -6, 0, 11.6, 1): x0, _, x1, _ = q; P += [fold(x0, x1, [(-6, -1), (24, -1), (31, .4), (96, .4), (103, -1), (134, -1)], 'paint', B)]+[slab(R(x0+4 if x0 > 99 else 4, y, x0+9 if x0 > 99 else 9, y+2.4), -1.2, -.4, 'dark', .1, .06) for y in (22, 102)]
    o = plate('door', R(27, 3, 229, 124.6), B, -.2, 'paint', 1); [hole(o, R(*q), 1.2, 'rubber', -.2, .3) for q in pair(256, 33.6, 10.8, 43.4, 14.6)+pair(256, 33.6, 112.6, 43.4, 116.6)+[(112.6, 11, 143.4, 17.2), (112.6, 111, 143.4, 116.4)]]; P.append(bevel(o, .45))
    P += [beam((58, 12), (198, 114), 6.4, -.3, .8, 'paint', .3), beam((58, 114), (198, 12), 6.4, -.3, .74, 'paint', .3), slab(R(121, 57, 135, 69), -.3, 1, 'paint', .4, .25)]+[slab(R(*q), -.3, .3, 'paint', .2, .12) for q in pair(256, 32.4, 50.6, 40.4, 77.4)+pair(256, 53.4, 8, 56.4, 119.6)]
    P += rivets([(x if s else 256-x, y) for s in (0, 1) for x in (48, 61, 89, 109) for y in (52.6, 64)], -.2, .55, .28, 7, 'steel')+rivets([(128, y) for y in (26, 35, 43, 84, 92, 100)], -.2, .45, .25, 6, 'steel'); return done('mcityb23', P, 128, 64, back=-9)

# ---- slotted girder and a rail above a studded board, 128 x 64 (minwall5)
def minwall5():
    scale(2, 64); B = -6; P = [ground(128, 64, 4.4)]; o = plate('girder', R(1, -6, 255, 30.6), B, 0, 'frame', .4); [hole(o, capsule(16+32*k, 16, 5.4, 2.1, math.pi/4), 1.8, 'rubber', 0, .3) for k in range(8)]; P.append(bevel(o, .3))
    P += [fold(-6, 262, [(32, -1.8), (33.4, -.4), (36.6, .5), (40, .1), (44, -1.4), (45.6, -1.4)], 'frame', B), fold(-6, 262, [(46.6, -1.6), (48, .2), (58.4, .2), (62.6, -1.8)], 'frame', B)]+[slab(R(*q), B, .8, 'frame', .4, .28) for q in pair(256, -6, 39, 13, 61.6)]+[slab(R(x-1.6, y, x+1.6, y+h), -1.8, e, 'steel', .15, .1) for x in (32, 96, 160, 224) for y, h, e in ((44.6, 3, -.7), (51.6, 6, .6))]+[slab(R(116, 50.8, 140.4, 58.6), 0, .75, 'steel', .3, .2)]
    P += [slab(R(1, 64.6, 255, 126.6), B, -.2, 'paint', .4, .3), pp(-1, ((62, 62.8), (192, 62.8), (187, 70.4), (67, 70.4)), .5, 'frame', .35, .2)]+rivets([(x, y) for x in (29, 95.6, 160, 226) for y in (80, 112)]+[(x, 96) for x in (64, 128, 192)], -.2, 1.5, .5, 10, 'steel'); return done('minwall5', P, 128, 64)

# ---- blue ceramic field in a steel frame, a band above and a pale board below, 128 x 128 (gotbwall4b)
def gotbwall4b():
    scale(1, 128); B = -6; w = 128; P = [ground(128, 128, 5)]+[slab(R(*q), B, -.4, 'frame', .4, .25) for q in pair(w, -3, -3, 3.6, 31)+pair(w, -3, 32, 3.6, 87)+pair(w, -3, 88, 3.6, 95.4)+pair(w, -3, 96.4, 3.6, 131)]
    P += [slab(R(4.4, -3, 123.6, 8.6), B, -1, 'dark', .4, .25)]; o = plate('band', R(4.4, 9.4, 123.6, 31.4), B, 0, 'paint', .6); [hole(o, r, 1, 'dark', 0, .2) for r in (R(4, 15.6, 6, 25.6), R(122, 15.6, 124, 25.6))]; P.append(bevel(o, .32)); P += [slab(R(x-.8, y, x+.8, y+3), -.1, .4, 'steel', .15, .1) for x in (16, 48, 80, 112) for y in (12.2, 25.4)]+[slab(R(x, y, x+8.6, y+2.2), -1.2, .4, 'steel', .3, .18) for x in (27.6, 91.8) for y in (7.6, 31)]
    P += [fold(4.4, 123.6, [(33.4, -2), (36, -.4), (85, -.4), (87, -2)], 'paint', B), slab(R(57, 84.6, 71, 88.2), -.6, .5, 'steel', .4, .25), fold(4.4, 123.6, [(88, -1), (89.4, .2), (93.4, .2), (95.2, -1)], 'frame', B)]+[slab(R(*q), .1, .6, 'steel', .2, .12) for q in pair(w, 7, 90.8, 13.4, 92.2)]
    P += [slab(R(4.4, 96.2, 123.6, 125.6), B, 0, 'paint', .5, .32), slab(R(57, 122.8, 71, 126.4), -.4, .7, 'steel', .4, .25)]+rivets([(x, y) for x in (9.4, 118.6) for y in (100.2, 120.8)], 0, 1.1, .45, 10, 'steel')+[slab(R(*q), -.5, .4, 'steel', .3, .2) for q in pair(w, 3, 106, 5.4, 116)]
    P += [slab(R(5+3.1*k, 126.8, 6.8+3.1*k, 131), -4, -.8, 'steel', .2, .1) for k in range(38)]; return done('gotbwall4b', P, 128, 128)

# ---- the same wall half as wide, with a slot in the band, 64 x 128 (gotbwall1)
def gotbwall1():
    scale(1, 128); B = -6; w = 64; P = [ground(64, 128, 5)]+[slab(R(*q), B, -.4, 'frame', .4, .25) for q in pair(w, -3, -3, 3.6, 31)+pair(w, -3, 32, 3.6, 87)+pair(w, -3, 88, 3.6, 95.4)+pair(w, -3, 96.4, 3.6, 131)]
    P += [slab(R(4.4, -3, 59.6, 8.6), B, -1, 'dark', .4, .25), slab(R(28, 7.6, 36.4, 9.4), -1.2, 0, 'steel', .2, .15), fold(4.4, 59.6, [(9.4, -1), (12.4, 0), (15.4, 0), (15.8, -.8)], 'frame', B), fold(6, 58, [(16.2, -3.8), (20.4, -3.8), (24, -1.2)], 'rubber', B), fold(4.4, 59.6, [(24.2, -.6), (25, 0), (30.4, 0), (31.4, -1)], 'frame', B)]
    P += [slab(R(*q), B, -.3, 'frame', .4, .2) for q in pair(w, 4.4, 15.6, 5.8, 24.6)]+rivets([(x, y) for x in (11.6, 52.4) for y in (13.8, 26.8)], 0, .9, .4, 8, 'steel')
    P += [fold(4.4, 59.6, [(32.2, -2.8), (38.4, -.8), (81, -.8), (87.2, -2.8)], 'dark', B)]+[slab(R(5+4.55*i, 38.8+4.25*j, 9+4.55*i, 42.5+4.25*j), -1.2, -.35, 'accent', .35, .18) for i in range(12) for j in range(10)]
    P += [fold(4.4, 59.6, [(88, -1), (89.4, .2), (93.4, .2), (95.2, -1)], 'frame', B)]+[slab(R(*q), .1, .6, 'steel', .2, .12) for q in pair(w, 7, 90.8, 13.4, 92.2)]
    P += [slab(R(4.4, 96.2, 59.6, 125.6), B, 0, 'paint', .5, .32)]+rivets([(x, y) for x in (8, 56) for y in (100.2, 120.8)], 0, 1.1, .45, 10, 'steel')+[slab(R(*q), -.5, .4, 'steel', .3, .2) for q in pair(w, 3, 106, 5.4, 116)]
    P += [slab(R(5.6+3.2*k, 126.8, 7.4+3.2*k, 131), -4, -.8, 'steel', .2, .1) for k in range(17)]; return done('gotbwall1', P, 64, 128)

# ---- narrow post with a long inset and two clamps, 16 x 128 (skpanel13)
def skpanel13():
    scale(1, 128); B = -4; P = [ground(16, 128, 3)]
    for f in (lambda y: y, lambda y: 126.4-y):
        g = lambda x0, y0, x1, y1: R(x0, min(f(y0), f(y1)), x1, max(f(y0), f(y1))); c = [(4.4, 1), (11.6, 1), (14, 5), (14, 13.6), (11.4, 14), (11.4, 21.4), (4.6, 21.4), (4.6, 14), (2, 13.6), (2, 5)]; c = [(x, f(y)) for x, y in c]
        P += [pp(B, c if f(0) == 0 else c[::-1], -.4, 'frame', .7, .3), slab(g(5, 1.4, 11, 16.2), -.5, 1, 'paint', .6, .35)]+[slab(g(*q), B, -.6, 'dark', .2, .12) for y in (14.8, 18) for q in pair(16, .9, y, 3.8, y+2.4)]+[slab(g(5, 16.8+1.4*k, 11, 17.6+1.4*k), -.5, 0, 'steel', .1, .05) for k in range(3)]
    o = plate('case', R(1.4, 22.8, 14.6, 105.8), B, 0, 'frame', .5); hole(o, R(3, 24, 13, 104.4), .9, 'paint', 0, .5); P += [bevel(o, .25), slab(R(-3, 65.4, 19, 71.6), B, .3, 'frame', .3, .2), slab(R(-3, 67.2, 19, 69.8), .1, .6, 'steel', .2, .12)]
    P += [slab(R(x, y, x+2, y+1.4), -1, -.5, 'steel', .15, .08) for x in (4.6, 9.4) for y in (24.8, 26.8, 28.8)]+[slab(R(6, 32.4, 10.2, 34), -1, -.5, 'steel', .15, .08), slab(R(4.6, 75.4, 11.6, 77.8), -1, -.4, 'steel', .2, .1), slab(R(5, 75.8, 9, 77.4), -.5, -.2, 'rubber', .1, 0), slab(R(5.6, 101.6, 10.4, 103.4), -1, -.5, 'steel', .15, .08)]+[slab(R(5, 96.4+1.2*k, 11, 97+1.2*k), -1, -.55, 'steel', .08, 0) for k in range(4)]; return done('skpanel13', P, 16, 128)

# ---- machine front with a hood, four lights, a bent pipe and a door, 32 x 128 (skpanel7)
def skpanel7():
    scale(1, 128); B = -6; P = [ground(32, 128, 5)]; P += [slab(R(1, -3, 31, 14.4), B, -.4, 'paint', .8, .4), slab(R(7.4, 2, 24.4, 11), -.6, 0, 'paint', .5, .3)]+rivets([(3, 2.4), (29, 2.4)], -.4, .8, .4, 8, 'steel')+[slab(R(*q), -.5, .1, 'steel', .15, .1) for q in pair(32, 1.8, 5.4, 6, 6.6)+pair(32, 1.6, 8.8, 6, 12.2)]
    o = plate('hood', poly((10, 14.2), (22, 14.2), (26.6, 17), (27.4, 28), (30.4, 29.4), (30.4, 32), (1.6, 32), (1.6, 29.4), (4.6, 28), (5.4, 17)), B, .2, 'frame', 1.2); hole(o, R(10, 20, 22, 31), 2.6, 'dark', .2, .5); P += [bevel(o, .35), slab(R(12.4, 21, 19.8, 26), -2.6, -1.8, 'rubber', .2, .1), slab(R(13, 27, 19, 30.4), -2.6, -.9, 'steel', .4, .2), slab(R(12.6, 14.8, 19, 17), .1, .6, 'steel', .2, .12)]+[slab(R(*q), B, -.6, 'frame', .5, .3) for q in pair(32, .8, 15.4, 4.4, 28.6)]
    P += [fold(8, 24, [(33, -2.6), (35.4, -1.4), (43, -1.4), (45.4, -2.6)], 'paint', B), slab(R(-3, 33, 35, 46), B, -3.4, 'frame', .2, .1)]+[slab(R(*q), B, 0, 'paint', .5, .3) for q in pair(32, 2.4, 36, 7, 45.4)]+[slab(R(*q), -.1, .4, 'steel', .12, .08) for q in pair(32, 3.4, 39.8, 5.6, 42.4)]+rivets([(4.6, 34.4), (27.4, 34.4)], -3.4, 1.2, 1.6, 8, 'frame')
    P += [slab(R(1.2, 47, 30.8, 62.4), B, 0, 'paint', .6, .35)]+[plate('light', rounded(x, y, x+3.8, y+3.6, .8), -.2, .45, 'lamp', .3) for x in (4, 9) for y in (49.4, 53.8)]+[slab(R(15.2, 48.6, 26, 53.4), -.1, .4, 'steel', .15, .1), slab(R(17, 49.2, 24, 52.8), .3, .5, 'dark', 0, 0), slab(R(24.2, 49.6, 25.4, 52.4), .3, .6, 'accent', .1, 0), slab(R(28, 49, 29.2, 53), -.1, .5, 'steel', .2, .1)]+[slab(R(x, 60, x+1.1, 61.4), -.1, .3, 'steel', .1, 0) for x in (4.6, 7)]+rivets([(27.8, 60.6)], 0, .7, .35, 7, 'steel')
    P += [slab(R(-3, 63.2, 35, 88.6), B, -2.6, 'paint', .2, .1), slab(R(1.6, 70.4, 17, 84.6), B, -1.4, 'paint', .4, .25), slab(R(3, 72.2, 15, 75), -1.5, -1.1, 'paint', .08, 0), slab(R(10.2, 77.4, 14, 85), -1.5, -1, 'steel', .15, .1), slab(R(23.4, 64, 31, 87), B, -2, 'paint', .4, .25)]+rivets([(15.8, 72.6), (15.8, 82.8)], -1.4, .6, .3, 7, 'steel')
    P += [tube([(20, 59.4), (20, 87), (3, 87), (3, 79.4)], 1.35, -.2, 'frame', 10, 4, 4), cyl('elbow', (-.1, *p2(20, 59.4)), X, 3, .9, 14, 'frame', 2.4)]+[slab(R(18.2, y, 21.8, y+1.8), -1.8, 1.4, 'steel', .3, .2) for y in (66.6, 78)]
    o = plate('door', poly((3.6, 90), (28.4, 90), (30.8, 92.4), (30.8, 125), (28.4, 127.4), (3.6, 127.4), (1.2, 125), (1.2, 92.4)), B, 0, 'paint', .8); hole(o, R(6.4, 105.4, 25.4, 121), 1.2, 'frame', 0, .5); hole(o, R(8, 95.6, 24, 102.4), .8, 'paint', 0, .4); P += [bevel(o, .35), slab(R(10, 97.8, 15.6, 99.6), -.9, -.4, 'dark', .1, 0), slab(R(10.4, 98, 12, 99.4), -.5, -.2, 'accent', .1, 0)]+[slab(R(*q), -.2, .5, 'steel', .15, .1) for q in pair(32, 1.6, 97, 3.4, 100.6)+pair(32, 1.6, 102, 3.4, 105)]
    P += rivets([(9.6+4.2*k+(2.1 if j % 2 else 0), 109.4+3*j) for j in range(4) for k in range(4 if j % 2 == 0 else 3)], -1.2, .8, .3, 7, 'frame')+rivets([(4.8, 124.2), (27.2, 124.2)], 0, .8, .4, 8, 'steel')+[slab(R(*q), -.2, .5, 'frame', .2, .12) for q in pair(32, 3.4, 107.6, 5.2, 122)]; return done('skpanel7', P, 32, 128)
