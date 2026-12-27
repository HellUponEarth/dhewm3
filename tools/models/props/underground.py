# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mars City Underground: air plant, electrical boxes, ceiling light and the sliding door with the kinked gap. Sizes and directions are the originals'."""
from kit import *
from office import rr, slab, X, Y, Z
from small import turned
from washroom import disc, screws, tube
from furniture import bent
from supplies import soft

def on(side):
    """parts on one wall of a box: returns slab(outline, inner, outer, material, taper, bevel, segments) with the outline read from outside, across to the right"""
    k, s = 'xy'.index(side[1]), 1 if side[0] == '+' else -1
    def at(a, z, d): return (s*d, s*a, z) if k == 0 else (-s*a, s*d, z)
    def part(q, d0, d1, mat='paint', tp=0, e=.14, seg=2, angle=30):
        o = loft('p', [[at(a, z, d0) for a, z in q], [at(a, z, d1) for a, z in (inset(q, tp) if tp else q)]], mat); return bevel(o, e, seg, angle) if e else o
    part.at = at; part.n = (s, 0, 0) if k == 0 else (0, s, 0); return part

def keyhole(f, a, z, d, t=0):
    """quarter-turn lock: a round cup with a slot that runs off to one side"""
    c, s = math.cos(t), math.sin(t); q = soft([(a+c*u-s*v, z+s*u+c*v) for u, v in rect(-1.2, -1.2, 4.2, 1.2)], .9, 5); r = [f(q, d-.1, d+.18, 'dark', .1, .05, 1), disc(f.at(a, z, d), f.n, 1.35, .42, 'steel', .1, 32)]
    return r+[bolt(f.at(a, z, d+.4), f.n, .55, .16, 'steel', 'socket'), f(soft([(a+c*u-s*v, z+s*u+c*v) for u, v in rect(1.9, -.55, 3.6, .55)], .4, 4), d+.05, d+.42, 'steel', .08, .05, 1)]

def pull(f, a0, a1, z, d, r=.42, out=1.5):
    """bar handle on two feet"""
    return [bent('bar', [f.at(a0, z, d-.2), f.at(a0, z, d+out), f.at(a1, z, d+out), f.at(a1, z, d-.2)], r, .8, 'steel', 14, 4)]+[disc(f.at(a, z, d), f.n, r*1.9, .22, 'steel', .06, 24) for a in (a0, a1)]

def flange(p, n, r, mat='steel', bolts=8):
    """bolted pipe collar"""
    n = Vector(n).normalized(); u = n.orthogonal().normalized(); v = n.cross(u); p = Vector(p)
    return [disc(tuple(p-n*.55), tuple(n), r+1.05, 1.1, mat, .14, 40)]+[bolt(tuple(p+n*.5+(u*math.cos(t)+v*math.sin(t))*(r+.55)), tuple(n), .26, .22, 'steel') for t in [2*math.pi*i/bolts for i in range(bolts)]]

def air_plant():
    """54 x 53 x 124 air processing unit: hood, ribbed intake, hopper, service hatch, control box, and pipework, motor and filter drum below"""
    P = []; F, B, L, R = on('-y'), on('+y'), on('-x'), on('+x')
    # cabinet and hood, one casting each, with a seam between them
    P.append(bevel(loft('core', [[(x, y, z) for x, y in rect(-24.6, -11.6, 24.6, 24.6, 1.4)] for z in (31.5, 104)], 'dark'), .2, 2))
    hood = loft('hood', [[(x, y, z) for x, y in rect(-26+i, -20.9+i, 26-i, 25.8-i, 1.6)] for z, i in ((103.7, 0), (118.6, 0), (121.2, 2.4))], 'paint')
    cut(hood, loft('c', [[(x, y, z) for x, y in rect(-20, -16, 20, 18, 2)] for z in (120.6, 123)], 'dark'))
    for s in (-1, 1): cut(hood, loft('c', [[(s*x, y, z) for y, z in rect(-19, 108.4, 23.6, 117.2, 1.2)] for x in (25.55, 28)], 'dark'))
    P.append(bevel(hood, .3, 3, 30)); P += [slab('v', rr(-17+k*5.8, -13, -13.4+k*5.8, 15, .8), 120.2, 120.95, 'dark', .12, 2) for k in range(6)]
    P.append(F(rect(-21.2, 105.6, 21.2, 118.4, 1.4), 20.6, 21.35, 'paint', .2, .18)); P += sum([keyhole(F, s*22.6-(3.0 if s > 0 else 0), z, 20.95, 0) for s in (-1, 1) for z in (106.4, 116.6)], [])
    P.append(F(rect(-14.6, 109.4, -.6, 114.8, .35), 21.2, 21.55, 'steel', .06, .06, 1)); P.append(F(rect(-14.1, 109.9, -3.2, 114.3, .25), 21.4, 21.66, 'dark', .05, .04, 1)); P.append(F(rect(-2.8, 109.9, -1.1, 114.3, .2), 21.4, 21.62, 'lamp', .04, .04, 1))
    for f in (L, R):
        k = 1 if f is R else -1   # across runs the other way round on the left wall
        for a0, a1 in ((-18.4, 1.4), (2.2, 23)): a, b = sorted((a0*k, a1*k)); P.append(f(rect(a, 109, b, 116.6, .9), 25.3, 25.95, 'paint', .15, .16)); P += screws([f.at(u, z, 25.92) for u in (a+1.3, b-1.3) for z in (110.2, 115.4)], f.n, .34)
        P += [f(rect(k*3.6-.5, 110.6, k*3.6+.5, 115, .4), 25.8, 26.05, 'rubber', 0, .04, 1), f(rr(k*19-1, 114.0, k*19+1, 115.6, .3), 25.8, 26.2, 'dark', .1, .06, 1)]
    # intake under the hood: a sloping chute with curved ribs
    P.append(bevel(plate('chute', [(-20.0, 103.8), (-9, 103.8), (-9, 93.0), (-12.4, 93.0), (-15.6, 97.4), (-18.2, 100.6)], -23.6, 23.6, 'dark'), .2, 2))   # plate() runs along x
    P.append(bevel(plate('lip', [(-20.6, 101.8), (-19.4, 101.4), (-18.6, 103.8), (-20.6, 103.8)], -24.6, 24.6, 'frame'), .2, 3))
    for i in range(9):
        x = -21+i*5.25; q = [(-20.2, 102.4), (-20.7, 100.8), (-19.8, 98.2), (-18.3, 95.4), (-16.4, 93.6), (-14.2, 93.2), (-13.4, 95.0), (-15.6, 98.6), (-17.4, 102.4)]; P.append(bevel(plate('rib', q, x-.75, x+.75, 'frame'), .3, 3, 25)); P.append(rod_x(x-1.15, x+1.15, -17.6, 97.6, .5))
    # front casting: cheeks that rise beside the hopper
    q = [(-25, 33.6), (25, 33.6), (25, 91.6), (23.6, 96.4), (17.8, 96.4), (15.6, 91.8), (15.6, 86.2), (-14.6, 86.2), (-16.6, 91.8), (-18.6, 96.4), (-23.6, 96.4), (-25, 91.6)]
    c = loft('front', [[(x, y, z) for x, z in q] for y in (-10, -24)], 'paint')
    cut(c, loft('c', [[(x, y, z) for y, z in ((-27, 89.6), (-13.8, 98.8), (-13.8, 120), (-27, 120))] for x in (-30, 30)], 'dark'))
    cut(c, F(rr(-5.8, 76.6, 5.8, 81.4, 1.2), 22.2, 26, 'dark', 0, 0)); cut(c, F(rect(-24.2, 74.0, 24.2, 74.5), 23.6, 26, 'dark', 0, 0)); P.append(bevel(c, .32, 3, 24))
    P.append(F(rr(-4.6, 79.0, 4.6, 80.6, .6), 22, 23.6, 'steel', .1, .15)); P += sum([[bolt(F.at(s*a, z, 23.95), F.n, .7, .34, 'steel', 'socket')] for s in (-1, 1) for a, z in ((22.8, 77), (22.8, 81.6), (19.4, 77), (19.4, 81.6))], [])
    # hopper: guides, a hinged flap and the filter cartridge
    P.append(bevel(plate('bed', [(-23.2, 86.0), (-22.6, 87.0), (-12, 95.6), (-11, 95.6), (-11, 84.6), (-23.2, 84.6)], -15.8, 16.8, 'dark'), .15, 2))
    for x0, x1, h, m in ((-13.6, -7.4, 1.5, 'frame'), (-6.8, 4.4, .9, 'frame'), (6.4, 14.4, 3.4, 'paint')):
        w = lambda u, o: (-23.0+u*10.6-o*.63, 87.0+u*8.6+o*.78); b = bevel(plate('unit', [w(.04, 0), w(.04, h*.7), w(.12, h), w(.9, h), w(.96, h*.6), w(.96, 0)], x0, x1, m), .22, 3); P.append(b)
        P += [bevel(plate('bar', [w(u, h-.1), w(u, h+.35), w(u+.07, h+.35), w(u+.07, h-.1)], x0+.9, x1-.9, 'steel' if m == 'paint' else 'dark'), .08, 2) for u in (.24, .44, .64)]
    P += [tube('lead', [(-10, -16.6, 93.9), (-10.4, -18.4, 95.0), (-3.0, -18.9, 94.2), (1.6, -20.4, 91.6), (6.6, -20.6, 92.6)], .42, 'rubber'), tube('lead', [(-1, -14.6, 95.6), (1.4, -16.8, 96.0), (3.2, -18.8, 93.6), (6.8, -18.6, 94.4)], .32, 'accent')]
    # service panel: hatch, hazard plate, handles; the control box stands proud on the right
    P.append(F(rect(-24, 34.6, 11.6, 73.4, .8), 23.6, 24.5, 'paint', .2, .2)); P += screws([F.at(a, z, 24.45) for a in (-22.6, 10.2) for z in (36, 54, 72)], F.n, .42)
    h = F([(-20.4, 37.0), (8.0, 37.0), (8.0, 49.2), (3.2, 55.0), (-15.6, 55.0), (-20.4, 49.2)], 24.2, 25.1, 'paint', .3, .22, 3); cut(h, F(rr(-14.4, 47.2, 1.8, 50.4, .3), 24.8, 27, 'dark', 0, 0), F(rr(-10.0, 40.4, -2.4, 42.6, .9), 24.3, 27, 'dark', 0, 0)); P.append(h)
    P.append(F([(-21.2, 36.2), (8.8, 36.2), (8.8, 49.6), (3.6, 55.9), (-16, 55.9), (-21.2, 49.6)], 24.1, 24.62, 'rubber', .1, .06, 1)); P.append(F(rr(-14.1, 47.5, 1.5, 50.1, .2), 24.6, 24.98, 'lamp', .04, .04, 1))
    P += [F([(-14.0+i*2.6, 47.55), (-12.7+i*2.6, 47.55), (-11.6+i*2.6, 50.05), (-12.9+i*2.6, 50.05)], 24.8, 25.03, 'rubber', 0, 0) for i in range(6) if -11.6+i*2.6 < 1.6]; P.append(F(rr(-9.4, 41.6, -3.0, 42.3, .3), 24.4, 25.0, 'steel', .08, .1))
    P += pull(F, -14.0, 1.6, 58.6, 24.5); P += [F(rr(a-1.2, 53.9, a+1.2, 57.0, .4), 24.2, 25.35, 'steel', .1, .12) for a in (-12.4, .2)]
    P.append(F(rect(-23.2, 65.6, -8.2, 71.8, .3), 24.4, 24.75, 'dark', .06, .06, 1)); P += [F(rect(a0, 60.6, a1, 64.8, .2), 24.4, 24.72, m, .05, .05, 1) for a0, a1, m in ((-23.2, -19.2, 'lamp'), (-18.6, -17.6, 'lamp'), (-17.0, -12.8, 'lamp'), (-12.4, -8.2, 'lamp'))]
    b = F(rect(12.6, 34.2, 25.2, 73.6, .9), 21, 26.6, 'frame', .9, .28, 3); cut(b, F(rr(14.8, 59.8, 23.2, 68.6, .4), 25.6, 28, 'dark', 0, 0), F(rr(15.2, 40.0, 22.8, 50.4, .6), 25.9, 28, 'dark', 0, 0)); P.append(b)
    P.append(F(rr(15.1, 60.1, 22.9, 68.3, .35), 25.2, 26.35, 'lamp', .15, .1)); P += [F(rr(15.9+i*2.15, 61.0+j*2.35, 17.6+i*2.15, 62.8+j*2.35, .25), 26.2, 26.75, 'frame' if (i+j) % 4 else 'accent', .12, .1) for i in range(3) for j in range(3)]
    P += [F(rr(15.6, 40.4, 22.4, 50.0, .5), 25.6, 26.35, 'paint', .15, .12)]+[F(rr(17, 42+k*1.5, 21, 42.7+k*1.5, .25), 26.2, 26.5, 'dark', 0, .04, 1) for k in range(4)]+[F(rr(17.6, 48.4, 20.4, 49.3, .3), 26.2, 26.9, 'steel', .1, .1)]
    P += [disc(F.at(a, 55.2, 26.5), F.n, 1.0, .5, m, .12, 32) for a, m in ((16.4, 'steel'), (19.1, 'accent'), (21.8, 'steel'))]+screws([F.at(a, z, 26.55) for a in (14.3, 23.6) for z in (35.9, 71.8)], F.n, .36)
    # side doors: slotted grip, triangular pipe window, labels, pinned hinges
    for f in (L, R):
        k = 1 if f is R else -1; q = lambda pts: [(k*a, z) for a, z in (pts if k > 0 else pts[::-1])]   # drawn for the right wall: front at -a
        door = f(q([(-22.4, 35.4), (18.6, 35.4), (18.6, 101.4), (-14.6, 101.4), (-17.4, 97.6), (-22.4, 92.8)]), 24.2, 25.9, 'paint', .25, 0)
        cut(door, f(q([(0.8, 38.6), (15.8, 38.6), (15.8, 64.4), (12.2, 64.4), (.8, 48.4)]), 24.7, 28, 'dark', 0, 0), f(q(rr(-18.4, 59.6, -13.8, 78.4, 1.1)), 24.6, 28, 'dark', 0, 0)); P.append(bevel(door, .28, 3, 30))
        w = f(q([(1.2, 39.0), (15.4, 39.0), (15.4, 64.0), (12.5, 64.0), (1.2, 48.6)]), 24.5, 26.15, 'frame', .3, 0); cut(w, f(q([(3.6, 41.2), (13.4, 41.2), (13.4, 60.4), (3.6, 47.4)]), 23, 28, 'dark', 0, 0)); P.append(bevel(w, .2, 2, 28))
        P += [tube('p', [f.at(k*12, 62, 25.0), f.at(k*12, 46, 25.0), f.at(k*11.4, 43.6, 25.0), f.at(k*2.4, 43.2, 25.0)], .95, 'steel'), tube('p', [f.at(k*9.4, 60, 24.9), f.at(k*9.4, 48.8, 24.9), f.at(k*8.6, 46.6, 24.9), f.at(k*2.4, 46.2, 24.9)], .6, 'accent')]+[disc(f.at(k*12, z, 24.8), Z, 1.35, .7, 'frame', .1, 28) for z in (48, 53)]
        P.append(f(q(rr(-17.7, 60.4, -14.5, 77.6, .8)), 24.1, 24.95, 'rubber', .1, .08)); P.append(f(q(rr(-16.8, 62.0, -15.4, 76.0, .6)), 24.6, 25.75, 'steel', .15, .16)); P.append(disc(f.at(-k*16.1, 81.0, 25.8), f.n, .95, .35, 'steel', .1, 28))
        P += [disc(f.at(k*13.4, 71.8, 25.8), f.n, 1.6, .5, 'dark', .12, 36), disc(f.at(k*13.4, 71.8, 26.1), f.n, .9, .35, 'steel', .1, 28)]; a, b = sorted((k*4.0, k*14.0)); P += [f(rr(a, z, b, z+h, .15), 25.8, 26.02, m, 0, .03, 1) for z, h, m in ((88.4, 1.8, 'lamp'), (85.6, 1.9, 'accent'))]
        P += [f(rr(a+i*1.7, 91.2, a+.9+i*1.7, 93.8, .1), 25.8, 25.98, 'lamp', 0, 0) for i in range(6)]
        for z in (42, 68, 94):
            for d in (-1, 1): P.append(cyl('pin', f.at(k*20.6, z+d*1.7-1.5, 25.2), Z, .85, 3.0, 24, 'steel' if d > 0 else 'frame'))
            u, v = sorted((k*18.4, k*20.8)); P.append(f(rr(u, z-3, v, z+3, .3), 24.6, 25.6, 'frame', .1, .12))
        P += screws([f.at(k*a, z, 25.85) for a, z in ((-20.6, 37.4), (-20.6, 57), (-20.6, 90.6), (-13.4, 99.6), (2, 99.6), (16.8, 99.6), (-8, 37.4))], f.n, .42)
        P += [f(q(rr(-24.2, z, -22.9, z+7, .3)), 23.8, 25.3, 'dark', .1, .12) for z in (40, 50, 76)]
    # back: sealed hatch with lamps and a grip
    P.append(B(rect(-24, 34.6, 24, 101.8, 1.2), 24.2, 25.1, 'paint', .2, .2)); P.append(B(rr(-14.6, 38.6, 12.6, 98.6, 5.2, 8), 24.9, 25.45, 'rubber', .2, .14)); h = B(rr(-13.4, 39.8, 11.4, 97.4, 4.4, 8), 24.9, 26.1, 'paint', .3, 0); cut(h, B(rr(-10.6, 42.4, 8.6, 57.6, 1.2), 25.8, 28, 'dark', 0, 0), B(rr(-9, 86, 7, 94, 1), 25.8, 28, 'dark', 0, 0)); P.append(bevel(h, .25, 3))
    P += [B(rr(-10.1, 42.9, 8.1, 57.1, 1), 25.6, 26.05, 'frame', .15, .12), B(rr(-8.5, 86.5, 6.5, 93.5, .8), 25.6, 26.05, 'frame', .15, .12)]+[bent('bar', [B.at(8.4, z, d) for z, d in ((62.6, 25.8), (62.6, 27.2), (71.4, 27.2), (71.4, 25.8))], .42, .7, 'steel', 14, 4)]
    P += [B(rr(6.6, z, 10.0, z+2.2, .3), 25.9, 26.45, m, .1, .1) for z, m in ((75.4, 'accent'), (78.8, 'lamp'))]+[cyl('pin', B.at(-15.2, z, 25.4), Z, .8, 5, 24, 'steel') for z in (45, 66, 87)]+sum([keyhole(B, s*21, z, 25.05, 0 if s < 0 else math.pi) for s in (-1, 1) for z in (37.6, 98.6)], [])
    P.append(B([(-4.8, 62.8), (2.8, 62.8), (-1, 66)], 26.0, 26.12, 'accent', 0, 0))
    # lower deck: plinth, frame posts, then the machinery
    P.append(bevel(loft('plinth', [[(x, y, z) for x, y in rect(-22, -20.6, 22.6, 23.4, 1.6)] for z in (-2.4, 3.6)], 'frame'), .3, 3)); P.append(bevel(loft('well', [[(x, y, z) for x, y in rect(-17, -10, 17.5, 16.5, 1)] for z in (3, 33)], 'dark'), .2, 2))
    P.append(bevel(loft('deck', [[(x, y, z) for x, y in rect(-24, -21.6, 24.4, 24.4, 1.4)] for z in (31.0, 34.0)], 'frame'), .28, 3))
    for x in (-20.4, 20.8):
        for y in (-18.6, 21.4): P.append(bevel(loft('post', [[(u, v, z) for u, v in rect(x-1.3, y-1.3, x+1.3, y+1.3, .4)] for z in (3.4, 31.2)], 'frame'), .16, 2)); P += [bolt((x, y-1.3 if y < 0 else y+1.3, z), (0, -1 if y < 0 else 1, 0), .42, .3) for z in (5.4, 29.2)]
    # front: finned heat exchanger, blower drum, suction elbow
    P.append(bevel(loft('hx', [[(x, y, z) for x, y in rect(-14.6, -20.4, 7.6, -9, .8)] for z in (21.2, 30.6)], 'dark'), .2, 2)); P += [bevel(loft('fin', [[(x+(z-21)*.14, y, z) for x, y in ((x0-.32, -22.0), (x0+.32, -22.0), (x0+.32, -18), (x0-.32, -18))] for z in (21.4, 30.4)], 'steel'), .08, 1) for x0 in [-14.0+i*1.55 for i in range(14)]]
    P += [disc((-19.2, -15.5, 25.6), (0, -1, 0), 4.4, 5.6, 'frame', .35, 56), disc((-19.2, -20.9, 25.6), (0, -1, 0), 3.3, .7, 'paint', .2, 48), disc((-19.2, -21.5, 25.6), (0, -1, 0), 1.1, .5, 'steel', .12, 32)]+[bolt((-19.2+3.85*math.cos(t), -21.05, 25.6+3.85*math.sin(t)), (0, -1, 0), .28, .2) for t in [i*math.pi/4 for i in range(8)]]
    P.append(bent('elbow', [(18.4, -16.8, 32), (18.4, -17.4, 23.4), (11.4, -17.8, 16.2), (11.4, -17.8, 3)], 3.5, 5.2, 'paint', 36, 8)); P += flange((18.4, -17.05, 28.6), (0, 0, 1), 3.5)+flange((11.4, -17.8, 9.6), (0, 0, 1), 3.5)+flange((11.4, -17.8, 4.1), (0, 0, 1), 3.5)
    P += [disc((-12.6, -9.5, 10.6), (0, -1, 0), 6.7, 11.4, 'frame', .5, 64), disc((-12.6, -20.7, 10.6), (0, -1, 0), 5.2, .8, 'paint', .25, 56), disc((-12.6, -21.3, 10.6), (0, -1, 0), 2.0, .6, 'dark', .15, 36)]+[bolt((-12.6+5.9*math.cos(t), -20.85, 10.6+5.9*math.sin(t)), (0, -1, 0), .34, .26) for t in [i*math.pi/5 for i in range(10)]]
    P += [bevel(turnedy('rib', -12.6, 10.6, 6.7, 7.1, y, y+.7), .1, 1) for y in (-18.6, -16.6, -14.6)]+[bevel(plate('strap', [(y, z) for y, z in rect(-17.6, 3.4, -15.8, 6.4)], -18.6, -6.6, 'dark'), .12, 2)]
    P.append(bevel(loft('gear', [[(x, y, z) for x, y in rect(-3.8, -20.2, 7.0, -8, 1)] for z in (3.4, 18.8)], 'paint'), .4, 3)); P.append(F(rr(-2.4, 5.4, 5.6, 16.8, .8), 20, 20.75, 'frame', .2, .18)); P += screws([F.at(a, z, 20.7) for a in (-1.4, 4.6) for z in (6.4, 15.8)], F.n, .32)+[F(rr(-.6, 8+k*1.7, 3.8, 8.8+k*1.7, .3), 20.6, 20.95, 'dark', 0, .06, 1) for k in range(4)]
    P += [bent('line', [(-3.6, -16, 20.0), (-6.4, -19.4, 20.0), (-18.6, -19.4, 19.6), (-21.6, -14, 19.6), (-21.6, 4, 19.6)], 1.25, 2.2, 'steel', 24, 6), tube('cable', [(7.0, -19.4, 14), (8.8, -21.6, 15.6), (8.6, -21.4, 24), (9.6, -19.8, 30.8)], .55, 'rubber'), tube('cable', [(7.0, -18.6, 11.6), (8.9, -21.0, 12.4), (15.6, -22.2, 9.4), (18.6, -20.8, 5.0), (19.6, -19.6, 3.6)], .5, 'accent')]
    # sides: corrugated return hose, header pipe with straps, small filters
    for s in (-1, 1):
        P.append(tube('hose', [(s*17, -9, 24), (s*20.6, -8, 24.2), (s*21.8, -1, 22.0), (s*21.8, 8, 13.6), (s*21.4, 14.6, 9.6), (s*20, 19, 9.4)], 2.6, 'rubber', .35, 28, .22, 1.1)); P += flange((s*18.4, -8.6, 24.0), (1, 0, 0), 2.7)
        P.append(bent('header', [(s*19.6, -14.6, 8.4), (s*19.6, 1.0, 8.4), (s*19.6, 1.0, 3.2)], 2.5, 3.6, 'paint', 32, 8)); P += flange((s*19.6, 1.0, 4.1), (0, 0, 1), 2.5); P += [disc((s*19.6, y, 8.4), Y, 2.95, 1.2, 'steel', .12, 36) for y in (-12.6, -6.2)]
        P += [disc((s*19.2, y, 14), Z, 2.5, 15.5, 'frame', .4, 40) for y in (13.6,)]+[disc((s*19.2, 13.6, z), Z, 2.75, .8, 'dark', .12, 40) for z in (17, 27)]+[tube('cable', [(s*17, 6, 31), (s*22.6, 5, 28), (s*22.8, 10, 27), (s*20.4, 13, 29.4)], .45, 'accent')]
        P.append(bevel(loft('box', [[(s*x, y, z) for y, z in rect(-7.2, 12.6, .2, 18.4, .6)] for x in (16, 20.4)], 'paint'), .25, 3)); P += [disc((s*20.3, y, 15.5), (s, 0, 0), .8, .4, m, .1, 24) for y, m in ((-5.2, 'accent'), (-1.8, 'steel'))]
    P += [bent('main', [(-15.6, 19.8, 32), (-15.6, 19.8, 20.4), (11.4, 19.8, 20.4), (11.4, 19.8, 3)], 3.5, 5.0, 'paint', 36, 8)]+flange((-2, 19.8, 20.4), (1, 0, 0), 3.5)+flange((11.4, 19.8, 11), (0, 0, 1), 3.5)+flange((11.4, 19.8, 4.1), (0, 0, 1), 3.5)+[bevel(loft('sump', [[(x, y, z) for x, y in rect(-17, 15, 4, 22.6, 1)] for z in (3.4, 14.4)], 'frame'), .4, 3), B(rr(-3, 5, 7, 12.8, .8), 22.4, 23.1, 'paint', .15, .15)]
    return join('skcube', P)
def rod_x(x0, x1, y, z, r): return bevel(cyl('rod', (x0, y, z), X, r, x1-x0, 20, 'steel'), .08, 1)
def turnedy(name, x, z, r0, r1, y0, y1, mat='steel', n=64):
    o = cyl(name, (x, y0, z), Y, r1, y1-y0, n, mat); cut(o, cyl('c', (x, y0-1, z), Y, r0-.3, y1-y0+2, n, mat)); return o

# ---- the double door with the kinked gap, modelled facing +x (y across, z up) and mirrored to the back ----
XF = (1, 0, 0)
def fp(q, x0, x1, mat='frame', tp=0, e=.12, seg=2, angle=30):
    o = plate('p', q, x0, x1, mat, tp); return bevel(o, e, seg, angle) if e else o
def turned2(q, s): return [(s*y, z) for y, z in (q if s > 0 else q[::-1])]
def bar(y, z, a, l, w): c, s = math.cos(a), math.sin(a); return [(y+c*u-s*v, z+s*u+c*v) for u, v in rect(-l/2, -w/2, l/2, w/2, w*.3)]

def pan(P, body, q, r):
    """a rounded pocket in the leaf's casting with a painted plate that sits in it on a rubber seal"""
    cut(body, plate('c', soft(q, r, 7), .9, 4, 'dark', taper=-.35)); P.append(plate('bed', inset(soft(q, r, 7), .1), .5, .95, 'dark'))
    P += [fp(inset(soft(q, r, 7), .55), .8, 1.4, 'rubber', .1, .1), fp(inset(soft(q, r, 7), 1.15), .8, 1.85, 'paint', .3, .22, 3)]

def clasp(P, body, y, z, d):
    """spring latch across the edge of a plate; d = +1 when the casting is above"""
    q = lambda a, b, w, c=.4: rect(y-w, min(z+d*a, z+d*b), y+w, max(z+d*a, z+d*b), c); cut(body, plate('c', q(-.6, 4.6, 3.1), 1.6, 4, 'dark'))
    P += [fp(q(-2.2, 3.9, 2.6), 1.3, 2.15, 'steel', .15), fp(q(1.4, 3.3, 1.8), 1.9, 2.42, 'dark', .15), cyl('pin', (2.05, y-2.4, z+d*.3), Y, .32, 4.8, 18, 'steel'), fp(q(-7.8, -2.9, 3.5), 1.7, 2.1, 'frame', .12), fp(q(-4.2, -3.5, 1.5, .2), 2.0, 2.3, 'dark', .05, .05, 1)]
    P += [bolt((2.1, y+s*2.9, z-d*7.0), XF, .28, .16, 'steel', 'socket') for s in (-1, 1)]+[fp(rect(y-2.6+i*1.3, min(z-d*6.6, z-d*4.9), y-1.8+i*1.3, max(z-d*6.6, z-d*4.9), .15), 2.0, 2.2, 'dark', .05, .04, 1) for i in range(5)]

def left_leaf():
    """y -64 to 10: tall plate with the hazard window above, small square plate below"""
    P = []; b = plate('body', [(-64, 0), (-10, 0), (-10, 39), (10, 69), (10, 119.9), (-64, 119.9)], 0, 2.2, 'frame')
    big, low = [(-14.6, 40), (4.4, 70.4), (4.4, 115), (-49.2, 115), (-49.2, 40)], [(-49.2, 5.4), (-15.2, 5.4), (-15.2, 35.8), (-49.2, 35.8)]
    pan(P, b, big, 3.4); pan(P, b, low, 2.8); clasp(P, b, -23, 115, 1); clasp(P, b, -23, 5.4, -1)
    cut(b, *[plate('c', rect(y0, z0, y1, z1, .25), 1.7, 4, 'dark') for y0, z0, y1, z1 in ((6.6, 98, 7.7, 110), (6.6, 74, 7.7, 88), (-12.8, 4, -11.9, 16), (-12.8, 22, -11.9, 34), (-60.4, 8, -59.4, 34), (-60.4, 48, -59.4, 72), (-60.4, 84, -59.4, 110), (-46, 117.6, -30, 118.4), (-46, 1.6, -30, 2.4))])
    cut(b, plate('c', [(-13.2, 37.6), (-12.4, 37.1), (6.2, 65.2), (5.4, 65.7)], 1.75, 4, 'dark')); P.append(bevel(b, .17, 2, 30))
    P += [bolt((2.18, y, z), XF, .5, .24) for y, z in ((-61.8, 3), (-61.8, 40), (-61.8, 78), (-61.8, 117), (-52.4, 38), (7.2, 117), (7.2, 92.6), (-12.3, 19))]
    # window with hazard bars, four clamps around it
    fr = fp(rect(-37.6, 75.6, -11.0, 92.4, .8), 1.7, 2.3, 'frame', .2, 0); cut(fr, plate('c', rect(-35.6, 77.6, -13.0, 90.4, .3), 1, 4, 'dark')); P.append(bevel(fr, .14, 2)); P.append(fp(rect(-35.8, 77.4, -12.8, 90.6), 1.6, 1.95, 'lamp', 0, 0))
    for i in range(4): w = plate('h', [(-39+i*7.6, 77.5), (-35.4+i*7.6, 77.5), (-27.4+i*7.6, 90.5), (-31+i*7.6, 90.5)], 1.8, 2.0, 'dark'); cut(w, plate('c', rect(-35.7, 77.5, -12.9, 90.5), 1, 3, 'dark'), op='INTERSECT'); P.append(w)
    P += [fp(rect(y-1.3, z-1.1, y+1.3, z+1.1, .3), 1.75, 2.2, 'steel', .15) for y in (-36.6, -12) for z in (73.6, 94.4)]
    # direction pod by the closing edge, stiffeners, screws
    P += [fp(soft([(-29.5, 51.5), (-9.4, 51.5), (-4.8, 59), (-29.5, 59)], 1.6, 5), 1.7, 2.1, 'frame', .15), disc((2.0, -26, 55.25), XF, 3.2, .3, 'dark', .1, 48), disc((2.25, -26, 55.25), XF, 2.2, .14, 'steel', .05, 48), fp([(-28.2, 55.25), (-25.2, 53.6), (-25.2, 56.9)], 2.3, 2.45, 'accent', 0, 0)]
    P += [fp(bar(y, z, a, 6.2, 1.0), 1.75, 2.15, 'frame', .15) for y, z, a in ((-43.6, 108, 2.0), (-2.2, 108, 1.14), (-43.6, 46, 1.14))]+[bolt((1.84, y, z), XF, .34, .16, 'steel', 'socket') for y in (-36, -28, -20) for z in (65, 47)]+[disc((1.8, y, z), XF, 1.15, .3, 'steel', .1, 32) for y, z in ((-22, 44.4), (-43.5, 29.6), (-21, 29.6))]
    P += grips(((-48.0, 92, 102), (-48.0, 50, 58), (3.2, 92, 102), (-48.0, 15, 24), (-16.4, 15, 24)))+tread(-44.4, -19.8, 9.6, 23)
    return ends(P, 'techdr2lft', ((10, 69.2, 119.9), (-10, 0, 38.8)), (-10, 39, 10, 69), -1)

def grips(rows): return [fp(rect(y-.45, z0, y+.45, z1, .25), 1.6, 2.2, 'dark', .1, .1) for y, z0, z1 in rows]
def tread(y0, y1, z0, z1):
    """raised anti-slip lozenges"""
    out = []; n = int((y1-y0)/2.05); m = int((z1-z0)/1.7)
    for j in range(m):
        for i in range(n):
            y, z = y0+1+i*2.05+(j % 2)*1.0, z0+.8+j*1.7; out.append(plate('t', [(y-.62, z), (y, z-.3), (y+.62, z), (y, z+.3)], 1.8, 1.97, 'paint', .1))
    return out

def ends(P, name, edges, kink, s):
    """rubber nose along the kinked edge; s: the way the leaf's body lies from that edge"""
    for y, z0, z1 in edges: P.append(fp(rect(min(y, y+s*.9), z0, max(y, y+s*.9), z1), 0, 1.5, 'rubber', 0, 0))
    y0, z0, y1, z1 = kink; P.append(plate('nose', [(y0, z0), (y1, z1), (y1+s*1.0, z1), (y0+s*1.0, z0)], 0, 1.5, 'rubber'))
    o = join(name, P); drop_faces(o, lambda c, m: c.x < .01 and m.x < -.9); return o

def right_leaf():
    """y -10 to 64: small plate above, large plate with the cut corner below"""
    P = []; b = plate('body', [(-10, 0), (64, 0), (64, 119.9), (10, 119.9), (10, 69), (-10, 39)], 0, 2.2, 'frame')
    top, big = [(15.6, 71.4), (49.6, 71.4), (49.6, 115), (15.6, 115)], [(-3.8, 5.4), (49.6, 5.4), (49.6, 66.8), (16.6, 66.8), (-3.8, 35)]
    pan(P, b, top, 3.2); pan(P, b, big, 3.4); clasp(P, b, 26, 115, 1); clasp(P, b, 26, 5.4, -1)
    cut(b, *[plate('c', rect(y0, z0, y1, z1, .25), 1.7, 4, 'dark') for y0, z0, y1, z1 in ((12.0, 98, 13.1, 110), (12.0, 74, 13.1, 88), (-7.6, 4, -6.6, 16), (-7.6, 20, -6.6, 32), (59.4, 8, 60.4, 34), (59.4, 48, 60.4, 72), (59.4, 84, 60.4, 110), (32, 117.6, 48, 118.4), (32, 1.6, 48, 2.4))])
    cut(b, plate('c', [(-5.4, 41.2), (-4.6, 40.7), (13.6, 68.2), (12.8, 68.7)], 1.75, 4, 'dark')); P.append(bevel(b, .17, 2, 30))
    P += [bolt((2.18, y, z), XF, .5, .24) for y, z in ((61.8, 3), (61.8, 40), (61.8, 78), (61.8, 117), (52.4, 69), (12.6, 117), (12.6, 92.6), (-7.1, 18))]
    P += [fp(soft([(8.6, 51.5), (29.5, 51.5), (29.5, 59), (13.6, 59)], 1.6, 5), 1.7, 2.1, 'frame', .15), disc((2.0, 26, 55.25), XF, 3.2, .3, 'dark', .1, 48), disc((2.25, 26, 55.25), XF, 2.2, .14, 'steel', .05, 48), fp([(25.2, 53.6), (28.2, 55.25), (25.2, 56.9)], 2.3, 2.45, 'accent', 0, 0)]
    P += [fp(bar(y, z, a, 6.2, 1.0), 1.75, 2.15, 'frame', .15) for y, z, a in ((43.8, 60.8, 1.14), (43.8, 12, 2.0), (2.6, 12, 1.14))]+[bolt((1.84, y, z), XF, .34, .16, 'steel', 'socket') for y in (17, 27, 37) for z in (47, 37)]+[disc((1.8, 22, 62.4), XF, 1.15, .3, 'steel', .1, 32)]+[disc((1.8, y, z), XF, 1.15, .3, 'steel', .1, 32) for y in (20, 45) for z in (76, 110)]
    P += [fp(rect(23.2, 84, 42.4, 101.6, 1.2), 1.75, 2.1, 'paint', .2)]+[fp(rect(25.4, 86.8+k*2.6, 40.2, 88.0+k*2.6, .4), 2.0, 2.3, 'frame', .12, .08, 1) for k in range(5)]
    P += grips(((48.4, 88, 98), (48.4, 50, 58), (16.8, 88, 98), (48.4, 18, 28), (-2.6, 18, 28)))+tread(7.6, 45.6, 15.4, 32)
    return ends(P, 'techdr2rt', ((10, 69.2, 119.9), (-10, 0, 38.8)), (-10, 39, 10, 69), 1)

def kink_frame():
    """128 x 128 portal with cut upper corners, 32 deep; the leaves run in the slot between its halves"""
    P = []; T = .4142
    def ring(prof, st, s=1):
        out = []
        for d, x in prof: y, z = [(56+d, 0), (56+d, 112+T*d), (48+T*d, 120+d)][st]; out.append((x, s*y, z))
        return out
    def piece(prof, a, b, s, mat='frame', e=.22):   # a, b = (station, station, share) along the portal
        def at(k): r0, r1, t = ring(prof, k[0], s), ring(prof, k[1], s), k[2]; return [tuple(Vector(p)*(1-t)+Vector(q)*t) for p, q in zip(r0, r1)]
        return bevel(loft('piece', [at(a), at(b)], mat), e, 3, 24) if e else loft('piece', [at(a), at(b)], mat)
    main = [(.0, 2.2), (.0, 9.8), (4, 16), (8, 16), (8, 2.2)]; core = [(.8, 2), (.8, 9.4), (4.6, 15.2), (8, 15.2), (8, 2)]; H = [0, .125, .46, .74, 1]
    for s in (-1, 1):
        P.append(piece(core, (0, 1, 0), (0, 1, 1), s, 'dark', 0)); P.append(piece(core, (1, 2, 0), (1, 2, 1), s, 'dark', 0))
        for a, b in zip(H, H[1:]):
            q = piece(main, (0, 1, a+.0012*(a > 0)), (0, 1, b-.0012*(b < 1)), s, 'frame', 0); z0, z1 = a*112, b*112; w = lambda y0, y1: (min(s*y0, s*y1), max(s*y0, s*y1))
            j = [[(x, s*y, z) for x, y in ((4, 54), (7.8, 54), (7.8, 56.7), (4, 56.7))] for z in (z0+3, z1-3)]; cut(q, loft('c', j, 'dark')); P.append(bevel(q, .22, 3, 24))
            P.append(bevel(loft('strip', [[(x, s*y, z) for x, y in ((4.5, 56.2), (7.3, 56.2), (7.3, 57), (4.5, 57))] for z in (z0+3.8, z1-3.8)], 'steel'), .12, 2))
        q = piece(main, (1, 2, .004), (1, 2, .996), s, 'frame', 0); P.append(bevel(q, .22, 3, 20))
        n = Vector((4, -s*6, 0)).normalized(); face = lambda t, z, o=0: tuple(Vector((9.8+t*6.2, s*(56+t*4), z))+n*o)   # a point on the slanted face: t across, o out of it
        def tag(t0, t1, z0, z1, o0, o1, mat, e=.12): return bevel(loft('tag', [[face(t, z, o) for t, z in rect(t0, z0, t1, z1)[::s]] for o in (o0, o1)], mat), e, 2)
        for z in (15.6, 78.8):   # straps round the post
            P += [tag(-.02, 1.0, z-1.9, z+1.9, -.1, .55, 'dark'), tag(.12, .62, z-1.1, z+1.1, .4, .95, 'steel'), fp(rect(*sorted((s*60.2, s*63.8))[:1], z-1.9, sorted((s*60.2, s*63.8))[1], z+1.9, .3), 15.6, 16.5, 'dark', .1)]+[tag(.3, .7, z+d, z+d+.7, -.1, .3, 'dark', .06) for d in (-4.6, 3.9)]
        for z in (32, 60):   # quarter-turn locks
            P += [tag(.16, .96, z-3.4, z+3.4, -.1, .6, 'frame'), tag(.28, .74, z-2.1, z+2.1, .4, .8, 'dark'), disc(face(.51, z, .7), n, 1.3, .35, 'steel', .1, 32), fp(rect(*sorted((s*60.4, s*63.4))[:1], z-3.0, sorted((s*60.4, s*63.4))[1], z+3.0, .4), 15.6, 16.6, 'frame', .15)]; P.append(bevel(loft('slot', [[face(.51+u/7.38, z+v, o) for u, v in bar(0, 0, .8, 1.9, .34)[::s]] for o in (1.0, 1.1)], 'dark'), .02, 1))
        P += [bolt(face(.5, z, 0), n, .9, .3, 'steel', 'socket') for z in (4.4, 96)]+[bolt((16, s*62, z), XF, .5, .3) for z in (8, 24, 46, 70, 90, 110)]+[tag(.2, .8, 37.4, 54.6, -.1, .22, 'lamp', .06), tag(.16, .84, 36.8, 55.2, -.1, .12, 'dark', .05)]
        c = [Vector((9.8, s*56, 112)), Vector((16, s*60, 113.66)), Vector((9.8, s*48, 120)), Vector((16, s*49.66, 124))]; m = sum(c, Vector())/4; nn = (c[1]-c[0]).cross(c[2]-c[0]).normalized(); nn = nn if nn.x > 0 else -nn; P.append(bolt(tuple(m), tuple(nn), .8, .3, 'steel', 'socket'))
    def head(prof, y0, y1, mat, e=.22): return bevel(loft('head', [[(x, y+(T*d*(1 if y > 0 else -1) if abs(y) > 47.5 else 0), 120+d) for d, x in prof] for y in (y0, y1)], mat), e, 3, 24) if e else loft('head', [[(x, y+(T*d*(1 if y > 0 else -1) if abs(y) > 47.5 else 0), 120+d) for d, x in prof] for y in (y0, y1)], mat)
    P.append(head(core, -48, 48, 'dark', 0)); P += [head(main, a, b, 'frame') for a, b in ((-47.95, -17.3), (17.3, 47.95))]
    # lamp housing in the middle of the lintel: a recess with a ribbed tube behind two brackets
    slot = [(.0, 2.2), (.0, 9.0), (.8, 10.0), (4.6, 14.4), (5.4, 16), (8, 16), (8, 2.2)]; P.append(head(slot, -17, 17, 'dark', .15)); nl = Vector((4, 0, -6)).normalized(); up = lambda t, y, o=0: tuple(Vector((9.8+t*6.2, y, 120+t*4))+nl*o)
    P.append(bevel(loft('tube', [[up(.5+r*math.cos(a)/7.4, y, -.7+r*math.sin(a)) for a in [i*2*math.pi/28 for i in range(28)] for r in (1.7,)] for y in (-12.4, 12.4)], 'lamp'), .2, 2, 40))
    for y in (-14.4, 14.4): P += [bevel(loft('br', [[up(t, v, o) for t, o in ((.0, -1.4), (.02, .5), (.98, .5), (1.0, -1.4))] for v in (y-1.9, y+1.9)], 'frame'), .2, 2), bolt(up(.5, y, .5), nl, .5, .26)]
    P += [bevel(loft('rib', [[up(t, v, o) for t, o in ((.18, -1.2), (.2, 1.15), (.8, 1.15), (.82, -1.2))] for v in (y-.22, y+.22)], 'steel'), .08, 1) for y in (-8.2, -4.1, 0, 4.1, 8.2)]
    P += [bolt(up(.5, y, 0), nl, .9, .3, 'steel', 'socket') for y in (-40, 40)]+[bolt((16, y, 126), XF, .5, .3) for y in (-44, -30, 30, 44)]
    for a, b in ((-47, -20), (20, 47)): P.append(bevel(loft('soffit', [[(x, y, 119.7) for x, y in rect(4.4, a, 7.6, b)], [(x, y, 120.4) for x, y in rect(4.4, a, 7.6, b)]], 'steel'), .1, 1))
    # sill: tread plate between two ramps
    P.append(bevel(loft('sill', [[(2.2, y, z) for z in (-.6, .0)]+[(9.9, y, .0), (15.9, y, -.0), (15.9, y, -.6)] for y in (-59.9, 59.9)], 'frame'), .05, 1)); P += [bevel(loft('stud', [[(x+r*1.5*math.cos(a), y+r*math.sin(a), z) for a in [i*math.pi/7 for i in range(14)]] for z, r in ((-.02, .62), (.16, .45))], 'steel'), .03, 1) for i in range(26) for x, y in ((5.0+(i % 2)*2.4, -52+i*4.16),)]
    o = join('techdr2frame', P); drop_faces(o, lambda c, m: c.z < -.55 and m.z < -.9); return o
