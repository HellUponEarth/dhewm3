# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Joints and end pieces for the big pipes that are part of the level's own geometry, see neo/renderer/WallPanels.h"""
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from airlock import bolt

def turned(prof, m, n=64, close=True):
    """ring turned around z from a closed section of (radius, z)"""
    rings = [[(r*math.cos(a), r*math.sin(a), z) for a in [2*math.pi*i/n for i in range(n)]] for r, z in prof]; return loft('turned', rings+(rings[:1] if close else []), m, not close)
def rim(r0, r1, z0, z1, m, c=.18, n=64): return turned([(r0, z0), (r1-c, z0), (r1, z0+c), (r1, z1-c), (r1-c, z1), (r0, z1)], m, n)

def joint():
    """bolted flanges on a sleeve, for a pipe of radius 10 along z"""
    P = [rim(9.7, 10.9, -11.4, 11.4, 'frame', .3)]
    for s in (-1, 1):
        a, b = sorted((s*.12, s*1.5)); P.append(rim(9.8, 13.6, a, b, 'frame', .3)); a, b = sorted((s*1.4, s*3.3)); P.append(turned([(10.4, a), (11.9 if s > 0 else 10.95, a), (10.95 if s > 0 else 11.9, b), (10.4, b)], 'frame'))
        P += [turned([(9.6, s*11.2-.35), (10.75, s*11.2-.3), (10.95, s*11.2), (10.6, s*11.2+.35), (9.6, s*11.2+.5)], 'steel')]   # weld seam
        a, b = sorted((s*6.2, s*8.4)); P.append(rim(10.6, 11.5, a, b, 'steel', .15)); P += [bevel(loft('lug', [[(x, y, z) for x, y in rr(11.0, -1.9, 13.4, 1.9, .5, 3)] for z in (a+.15, b-.15)], 'steel'), .15, 1), bolt((12.4, 1.9, s*7.3), Y, .55, .4), bolt((12.4, -1.9, s*7.3), (0, -1, 0), .55, .4)]
        P += [bolt((12.45*math.cos(t), 12.45*math.sin(t), s*1.5), (0, 0, s), .62, .5) for t in [2*math.pi*(i+.5)/16 for i in range(16)]]
    P.append(turned([(9.8, -.15), (13.2, -.15), (13.2, .15), (9.8, .15)], 'rubber'))   # gasket
    P += [bevel(loft('plate', [[(math.cos(t)*r, math.sin(t)*r, z) for t, z in rr(-.24+math.pi, 3.9, .24+math.pi, 5.7, .06, 3)] for r in (10.7, 11.12)], 'accent'), .04, 1)]
    P += [disc((0, -10.8, -4.9), (0, -1, 0), 1.5, .9, 'steel', .2, 24), bevel(cyl('plug', (0, -11.6, -4.9), (0, -1, 0), .85, .8, 6, 'steel'), .1, 1)]
    return join('pipe_joint', P)

def cap():
    """collar where a pipe goes into a wall, and the mouth of an open pipe end: 28 x 28, x out of the wall, centre at (14, 14)"""
    P = []; n = 72; Rm = lambda prof, m: loft('ring', (lambda R: R+R[:1])([[(x, 14+r*math.cos(a), 14+r*math.sin(a)) for a in [2*math.pi*i/n for i in range(n)]] for r, x in prof]), m, False)
    P.append(Rm([(9.9, -3.6), (13.9, -3.6), (13.9, .9), (13.4, 1.5), (10.9, 1.5), (10.3, .9), (9.9, .5)], 'frame'))
    P.append(Rm([(9.95, .4), (10.9, 1.2), (10.9, 2.1), (10.6, 2.4), (10.1, 2.4), (9.8, 2.1)], 'steel'))
    P += [bolt((1.5, 14+12.2*math.cos(a), 14+12.2*math.sin(a)), X, .62, .5) for a in [2*math.pi*i/12 for i in range(12)]]
    for a in [math.pi/4+math.pi/2*i for i in range(4)]:   # wedge clamps between the bolts
        c, s = math.cos(a), math.sin(a); P.append(bevel(loft('clamp', [[(x, 14+c*u-s*v, 14+s*u+c*v) for u, v in rr(11.0+t, -1.0+t, 13.6-t, 1.0-t, .3, 3)] for x, t in ((1.3, 0), (2.1, .2))], 'steel'), .1, 1))
    P.append(cyl('floor', (-3.4, 14, 14), X, 10.2, .4, n, 'dark')); P += [Rm([(9.9, -3.2), (9.9, .2), (9.5, .2), (9.5, -3.2)], 'rubber')]
    for s in (-1, 1): P += [bevel(loft('grip', [[(x, 14+y, 14+s*z) for y, z in ((-1.3, 9.7), (1.3, 9.7), (.9, 6.4), (-.9, 6.4))] for x in (-3.2, -.4)], 'frame'), .25, 2), bolt((-.4, 14, 14+s*8.2), X, .5, .35)]
    return join('pipe_cap', P)
