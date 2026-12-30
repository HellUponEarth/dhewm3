# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the work light run through the Erebus ruins, a yellow cable with three caged tube lamps between its lengths."""
from tumbler import *

RUN = [[(96.9, -375.1, -369.8), (101.5, -377, -375.5), (108.7, -379.8, -378.5), (115.9, -382.4, -378.8), (125.4, -386.5, -378.6), (133.7, -391.6, -379.2), (139.2, -397.6, -379.2), (141.8, -405.3, -379.3), (142.2, -414.8, -379.5), (140.1, -424.3, -379.7),
        (134.9, -432.3, -379.8), (126.2, -438, -380), (114.1, -442.1, -380), (99, -444, -379.5), (81.6, -441.8, -378.3), (58.6, -430.9, -376.7), (6.6, -408.8, -376.4), (-194.3, -351.2, -377.7), (-235, -337, -376.8), (-275, -317.7, -359.2),
        (-317.6, -295.6, -348.8), (-346.4, -268.8, -343.1), (-361.3, -242, -341.2), (-366.1, -215.5, -332), (-363.8, -202.3, -326.1)],
       [(-351.2, -167, -307.6), (-346.8, -156.3, -302), (-333.8, -131.1, -285.9), (-325.2, -91.3, -269.8), (-323.5, -49.2, -253.1), (-331.6, -17.7, -241.5), (-349.6, 21.2, -228), (-365.8, 61.8, -215), (-367.2, 78, -209.1)],
       [(-359.6, 115.8, -192.8), (-353.2, 128.6, -187.3), (-293.2, 182.3, -154.5), (-268.6, 209.2, -137.8), (-255.7, 239.4, -122.4), (-246.8, 271.4, -111.2), (-235, 299.7, -101.8), (-228.6, 308, -98.3)],
       [(-196, 322.2, -83.7), (-188, 324.1, -80), (-151, 325.5, -67), (-114, 320.6, -54.9), (-84.3, 309.8, -45.7), (-60.1, 292, -37.8), (-39.1, 268.2, -37.8), (-28.3, 241.2, -37.6), (-26.6, 215.1, -37.8), (-35.3, 187.7, -37.7),
        (-65.8, 133.9, -37.8), (-73.4, 124.2, -44), (-79.3, 120.5, -60.9), (-77.1, 123.3, -84.4), (-60, 131.3, -107.8)]]
LAMPS = [((-363.1, -200.4, -325), (-351.9, -169, -308.6)), ((-366.8, 80.2, -208.2), (-360, 113.6, -193.8)), ((-226.8, 309.3, -97.5), (-198, 321.1, -84.6))]
def frame_(a, b):
    a, b = Vector(a), Vector(b); d = (b-a).normalized(); u = d.cross(Vector((0, 0, 1))).normalized(); return a, b, d, u, u.cross(d)

def run():
    P = []
    for k, q in enumerate(RUN):
        c = spline(q, 5); P.append(sweep(c, 1.12, 'paint', n=12)); L = [0]
        for a, b in zip(c, c[1:]): L.append(L[-1]+(Vector(b)-Vector(a)).length)
        at_ = lambda s: next(((Vector(a).lerp(Vector(b), (s-l)/(m-l)), (Vector(b)-Vector(a)).normalized()) for a, b, l, m in zip(c, c[1:], L, L[1:]) if l <= s <= m), (Vector(c[-1]), (Vector(c[-1])-Vector(c[-2])).normalized()))
        # splice sleeves at uneven distances, a band of tape here and there
        s = 38+17*k; i = 0
        while s < L[-1]-30:
            p, d = at_(s); w = (7, 2.6, 4.4)[i % 3]; r = (1.62, 1.26, 1.3)[i % 3]; P.append(lathe([(.9, -w/2), (r-.18, -w/2), (r, -w/2+.3), (r, w/2-.3), (r-.18, w/2), (.9, w/2)], tuple(p), tuple(d), ('dark', 'rubber', 'rubber')[i % 3], 0, 16))
            if i % 3 == 0: P += [lathe([(1.4, h-.3), (1.85, h-.3), (1.85, h+.3), (1.4, h+.3)], tuple(p), tuple(d), 'steel', .08, 16) for h in (-2.2, 2.2)]
            s += (71, 96, 54, 118)[(i+k) % 4]; i += 1
        # the ends that go into a lamp are ribbed boots; the two outer ends stop in a plug
        for e, (p, o) in enumerate(((c[0], c[2]), (c[-1], c[-3]))):
            d = (Vector(o)-Vector(p)).normalized(); free = (k, e) in ((0, 0), (3, 1)); prof = [(.6, -.6)]+[(2.05-.05*j+(.0 if j % 2 else -.32), -.6+.62*j+h) for j in range(8) for h in (.05, .5)]+[(.6, 4.6)]
            P.append(lathe(prof, p, tuple(d), 'rubber', 0, 16))
            if free: P.append(lathe([(.05, -2.4), (1.5, -2.4), (1.8, -2.1), (1.8, .4), (.05, .4)], p, tuple(d), 'steel', .12, 20))
    for a, b in LAMPS:
        a, b, d, u, v = frame_(a, b); n = (b-a).length
        for p, s in ((a, 1), (b, -1)):   # end caps: threaded collar, body, seal
            P += [lathe([(.05, -2.2), (1.9, -2.2), (2.3, -1.8), (2.3, 1.5), (2.05, 1.8), (.05, 1.8)], tuple(p), tuple(d*s), 'frame', .14, 28), lathe([(1.5, 1.6), (1.85, 1.6), (1.85, 2.3), (1.5, 2.3)], tuple(p), tuple(d*s), 'rubber', .1, 24)]
            P += [bevel(loft('lug', [[tuple(p+d*s*z+r*(x)+t*y) for x, y in ((1.9, -.55), (2.75, -.55), (2.75, .55), (1.9, .55))] for z in (-1.2, 1)], 'frame'), .15, 2, 30) for r, t in ((u, v), (-u, -v), (v, -u), (-v, u))]
        for g in range(4):   # wire guard: four rods and three rings
            w = math.pi/2*g; r = u*math.cos(w)+v*math.sin(w); P.append(sweep([tuple(a+d*z+r*2.45) for z in (.4, n*.5, n-.4)], .2, 'steel', n=8))
        for z in (.25, .5, .75): m = a+d*n*z; P.append(sweep([tuple(m+(u*math.cos(t)+v*math.sin(t))*2.45) for t in np.linspace(0, 2*math.pi, 25)[:-1]], .2, 'steel', closed=True, n=8))
        m = a+d*n*.5; P.append(sweep([tuple(m+v*2.4+d*3), tuple(m+v*4+d*2.4), tuple(m+v*4.8), tuple(m+v*4-d*2.4), tuple(m+v*2.4-d*3)], .22, 'steel', n=8))
    return join('ruin_wire', flat(P))

def tubes(n=16):
    """the glowing glass with the game's own material"""
    for a, b in LAMPS:
        a, b, d, u, v = frame_(a, b); a, b = a+d*1.5, b-d*1.5; q = lambda p, t: tuple(p+(u*math.cos(t)+v*math.sin(t))*1.4)
        for i in range(n):
            s, t = 2*math.pi*i/n, 2*math.pi*(i+1)/n; yield ('textures/base_light/gottubelight', q(a, s), q(a, t), q(b, t), q(b, s), ((0, i/n), (0, (i+1)/n), (1, (i+1)/n), (1, i/n)))
SOLID = [(tuple(x-2 for x in p), tuple(x+2 for x in p)) for l in LAMPS for p in l]
