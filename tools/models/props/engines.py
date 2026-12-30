# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Portable generator of the caves, gas bottles under the ceiling of Delta Labs, hanging display of Mars City, teleporter console."""
from yard import *
from office import slab, frame_at
from station import turned as solid
import consoles as C

GUI = 'textures/common/entitygui'; UV4 = ((0, 0), (1, 0), (1, 1), (0, 1))
def tx(prof, m, y, z, n=64, e=.2):
    """turned part lying along x round (y, z), profile (radius, x) with x growing"""
    return bevel(moved([solid(prof, m, n)], Matrix(((0, 0, 1, 0), (1, 0, 0, y), (0, 1, 0, z), (0, 0, 0, 1))))[0], e, 2, 30)
def bend(pts, r, n=7):
    """the corners of a path rounded with radius r"""
    q = [Vector(p) for p in pts]; out = [q[0]]
    for a, b, c in zip(q, q[1:], q[2:]):
        u, v = (a-b).normalized(), (c-b).normalized(); out += [(b+u*r)*(1-t)**2+b*2*t*(1-t)+(b+v*r)*t*t for t in [i/n for i in range(n+1)]]
    return [tuple(p) for p in out+[q[-1]]]

# ---- generator: tube cage, dark tank with the display on it, red hood, two drums ----
GEN_Q = [(-4.76, .13, 40.94), (-15.14, .13, 40.94), (-15.14, -7.28, 46.66), (-4.76, -7.28, 46.66)]
def generator_gui(): yield (GUI, *GEN_Q, UV4)
def tube_path(pts, r, m, n=12):
    q = [Vector(p) for p in pts]; R = []
    for i, p in enumerate(q):
        t = (q[min(i+1, len(q)-1)]-q[max(i-1, 0)]).normalized(); u = t.cross(Vector((0, 1, 0)) if abs(t.y) < .9 else Vector((1, 0, 0))).normalized(); v = t.cross(u); R.append([tuple(p+u*r*math.cos(a)+v*r*math.sin(a)) for a in [2*math.pi*k/n for k in range(n)]])
    return loft('tube', R, m)
def generator():
    P = []
    for y in (-9.45, 9.75): P += [tube_path(bend([(-18.7, y, 38), (-18.7, y, .6), (17.6, y, .6), (17.6, y, 38)], 2.6), .56, 'steel')]
    for x in (-18.7, 17.6): P += [tube_path(bend([(x, -9.45, 37), (x, -9.45, 41.5), (x, 9.75, 41.5), (x, 9.75, 37)], 1.8), .56, 'steel')]+[bevel(cyl('sleeve', (x, y, 36.2), Z, .75, 2.2, 14, 'dark'), .1, 1) for y in (-9.45, 9.75)]+[bevel(cyl('grip', (x, -4.4, 41.5), Y, .85, 9.2, 16, 'rubber'), .15, 2)]
    P += [bevel(cyl('bar', (x, -9.45, .62), Y, .5, 19.2, 12, 'steel'), .05, 1) for x in (-14.4, 13.05)]+[disc((x, y, 1.1), Z, 1.1, .9, 'rubber', .15, 20) for x in (-14.4, 13.05) for y in (-6, 6.4)]+[H(rr(x-1.6, -7.4, x+1.6, 7.8, .4), 1.9, 2.5, 'frame', .12) for x in (-14.4, 13.05)]
    # fuel tank block on the left, bridge under the hood
    P += [F(ccw([(-18.2, 18.4), (-17.3, 17.7), (-10.6, 17.7), (-7.4, 20.6), (-7.4, 30), (-1.2, 30), (-1.2, 39.3), (-15.8, 39.3), (-18.2, 35.7)]), -9.7, 10.2, 'frame', .5, 3)]
    for y, d in ((-9.7, -1), (10.2, 1)):
        a = lambda k, w: sorted((y-d*.2, y+d*w))
        P += [F(rr(-16.8, 20, -9.4, 29, .7), *a(0, .35), 'dark', .15), F(rr(-16, 21, -10.2, 28, .5), *a(0, .6), 'frame', .18)]+[F(rr(-15.2, 22+i*1.5, -11, 22.8+i*1.5, .3), *a(0, .85), 'dark', .1, 1) for i in range(4)]+[F(rr(-13.6, 31.6, -4.2, 36.6, .5), *a(0, .3), 'dark', .1)]+[bolt((x, y+d*.05, z), (0, d, 0), .42, .28) for x, z in ((-16.8, 19), (-9.2, 19), (-16.6, 35), (-2.4, 31.2), (-2.4, 38))]
    # hood with a white band, cooling slits, starter grip
    P += [F(ccw([(-1.0, 29.9), (14.4, 29.9), (17, 31.6), (17.1, 35.7), (14.8, 39.2), (-1.0, 39.2)]), -9.8, 10.3, 'paint', .8, 4), F(rr(-1.5, 29.6, -.7, 39.5, .2), -9.95, 10.45, 'steel', .1)]
    for y, d in ((-9.8, -1), (10.3, 1)): P += [F(rr(.6, 31.2, 16.2, 32.1, .2), *sorted((y-d*.3, y+d*.12)), 'lamp', .04, 1)]
    P += [F(rr(1.4+i*1.35, 33.2, 2.1+i*1.35, 36.4, .3), -10.1, -9.6, 'dark', .06, 1) for i in range(9)]+[H(rr(1+i*1.9, -6.4, 2.1+i*1.9, 6.8, .4), 39, 39.45, 'dark', .12) for i in range(7)]
    P += [disc((14.0, -5, 38.6), (.55, 0, .83), 1.5, 1.6, 'steel', .2, 28), W(rr(-5.5, 28.2, -1.2, 36.8, .8), 16.4, 18.7, 'frame', .35, 3), W(rr(-4.7, 29.2, -2, 35.8, .5), 18.5, 18.95, 'dark', .12), rod([(18.2, -3.3, 28.6), (18.4, -3.3, 25), (17.4, -3.3, 21.6), (15.4, -3.1, 19)], .32, 'rubber', 10)]+[bolt((17, y, z), X, .4, .3) for y in (-7.8, 8.4) for z in (32.4, 35)]
    # two drums (alternator, engine), red bells to the right with a bolt circle and a small badge
    for z in (24.2, 10):
        P += [tx([(6.9, .4), (7.4, .9), (7.4, 10.4), (6.9, 10.9)], 'steel', -1.3, z, 56)]+[tx([(7.85, x), (7.85, x+.7)], 'frame', -1.3, z, 56, .1) for x in (1.2, 3, 4.8, 6.6, 8.4)]
        P += [tx([(7.7, 10.2), (7.8, 11), (7.4, 13.4), (6.2, 15.4), (5.4, 15.8), (4.9, 17.2), (4.2, 17.8), (0.01, 18)], 'paint', -1.3, z, 56, .15), tx([(3.1, 17.4), (3.1, 18.15), (2.6, 18.4), (.01, 18.4)], 'frame', -1.3, z, 40, .1), F(rr(17.9, z-.6, 18.6, z+.6, .2), -2.8, .2, 'lamp', .06, 1)]
        P += [bolt((15.2, -1.3+6.5*math.cos(a), z+6.5*math.sin(a)), (.8, .6*math.cos(a), .6*math.sin(a)), .42, .4) for a in round_(8, .39)]
    # crankcase on the left, exhaust, hoses, oil cap
    P += [tx([(6, -17.8), (7.4, -16.4), (7.8, -14.4), (7.8, -8), (7, -7.2), (6.2, -7.2), (6.2, -1.6), (6.8, -1.2), (6.8, .5)], 'frame', -1.4, 10.2, 56), tx([(4.2, -18.4), (4.2, -17.4)], 'steel', -1.4, 10.2, 40), tx([(1.2, -18.8), (1.2, -18)], 'dark', -1.4, 10.2, 6, .1)]+[tx([(8.2, x), (8.2, x+.5)], 'frame', -1.4, 10.2, 56, .08) for x in (-14, -12.5, -11, -9.5)]
    P += [H(rr(-15.6, -6, -8.6, 3, .8), 15, 19, 'frame', .3), H(rr(1.6, -5.2, 13.6, 2, .6), 1.8, 4.6, 'dark', .25), F(rr(-6.8, 4.2, -1.8, 9.8, .6), 3.8, 6.4, 'frame', .25), F(rr(-6.2, 4.8, -2.4, 9.2, .4), 6.2, 6.8, 'dark', .12)]
    P += [tube_path(bend(p, 1.8), r, m) for p, r, m in (([(-4, 5.6, 9), (-4, 8, 14), (-4, 6.6, 19), (-6, 6, 26)], .55, 'rubber'), ([(-5, -7.4, 9.6), (-4.2, -9, 15), (-5.4, -6.6, 20), (-8, -6, 27)], .5, 'rubber'), ([(-2.6, -5, 14), (-1.6, -6.8, 19), (-2.2, -4, 26), (-2.2, -3, 31)], .75, 'steel'), ([(-3.4, 3, 12), (-2.2, 5, 18), (-3, 4, 24), (-3, 3, 31)], .4, 'accent'))]
    P += [disc((-6.4, 5.4, 39), Z, 1.9, 1.4, 'steel', .25, 32), disc((-6.4, 5.4, 40.2), Z, .9, .35, 'dark', .1, 6)]
    # display on its wedge
    b = W([(1.4, 39), (1.4, 39.9), (-7.9, 47.1), (-9.3, 46.6), (-9.0, 39)], -15.95, -3.95, 'dark', .3, 3); c = sum((Vector(p) for p in GEN_Q), Vector())/4; up = Vector(GEN_Q[2])-Vector(GEN_Q[1]); M = frame_at(tuple(c), (-1, 0, 0), tuple(up))
    f = slab('rim', rr(-5.9, -5.4, 5.9, 5.4, .5), -.5, .45, 'frame', 0); cut(f, slab('c', rr(-4.95, -4.45, 4.95, 4.45, .25), -2, 2, 'dark', 0)); P += [b]+moved([bevel(f, .12, 2, 30), slab('glass', rr(-5.1, -4.6, 5.1, 4.6, .2), -.45, -.12, 'screen', .02, 1)]+[bolt((x, y, .45), Z, .22, .15) for x in (-5.45, 5.45) for y in (-4.9, 4.9)], M)
    P += [F(rr(-14.6, 41, -5.4, 45, .4), -9.7, -9.0, 'frame', .12)]
    return join('skgenerator', flat(P))
GEN = [((-19.2, -10, 0), (18.4, 10.3, 39.3)), ([(1.4, 39.2), (1.4, 40), (-8, 47), (-9.3, 46.5), (-9.2, 39.2)], -16, -4)]

# ---- three gas bottles and a valve cabinet, hung under a ceiling ----
def bottle(y, z, a):
    P = [tx([(43.4, -62), (43.4, 72)], 'dark', y, z, 96, .3), tx([(46.6, -60), (47.6, -59), (47.6, -9.4), (46.6, -8.4)], 'paint', y, z, 120, .3), tx([(46.6, -6.6), (47.6, -5.6), (47.6, 69), (46.6, 70)], 'paint', y, z, 120, .3)]
    dome = lambda x0, x1: [(47*math.cos(t), x0+(x1-x0)*math.sin(t)) for t in [math.pi/2*i/16 for i in range(16)]]+[(8, x1)]
    lo = dome(-61, -96); P += [tx([(r, x) for r, x in lo][::-1], 'frame', y, z, 120, 0), tx(dome(71, 106), 'frame', y, z, 120, 0)]
    for x, w, r in ((-61, 5, 48.4), (-9.6, 4.2, 48.6), (67.4, 5, 48.4)): P += [tx([(r-1, x), (r, x+.6), (r, x+w-.6), (r-1, x+w)], 'steel', y, z, 120, .15)]
    P += [tx([(9.5, -99.9), (11, -98.6), (11, -93)], 'steel', y, z, 48), tx([(4.6, -103), (4.6, -99)], 'dark', y, z, 6), tx([(11, 102), (11, 107.6), (9.5, 109)], 'steel', y, z, 48), tx([(5, 108), (5, 111.1)], 'dark', y, z, 32)]+[bolt((108.8, y+8*math.cos(t), z+8*math.sin(t)), X, .9, .6) for t in round_(6)]
    # clamp of the straps, plate with the gauge
    for x in (-58.5, -7.5, 69.9): c, s = math.cos(a), math.sin(a); p = Vector((x, y+c*49, z+s*49)); P += [bevel(cyl('screw', tuple(p-Vector((0, -s*5, c*5))), (0, -s, c), 1.5, 10, 16, 'steel'), .2, 1)]+moved([slab('lug', rr(-2.2, -1.2, 2.2, 1.2, .4), -2, 2.4, 'frame', .25)], Matrix.Translation(p+Vector((0, -s, c))*3) @ frame_at((0, 0, 0), X, (0, -s, c)))+moved([slab('lug', rr(-2.2, -1.2, 2.2, 1.2, .4), -2, 2.4, 'frame', .25)], Matrix.Translation(p-Vector((0, -s, c))*3) @ frame_at((0, 0, 0), X, (0, -s, c)))
    return P
def ceiling_tanks():
    P = bottle(25.7, -89.2, -.6)+bottle(-22.5, -10.2, -2.2)+bottle(72.8, -11.2, -.4)
    b = W(ccw([(-127.4, -28.7), (-112.8, -51.6), (-72.4, -51.6), (-69, -48.6), (-69, 77.2), (-125.6, 77.2), (-127.4, 74.8)]), -69.8, 79, 'paint', 1.2, 4); P += [b]
    P += [W(ccw([(-128.4, -28.9), (-113.2, -52.6), (-71.9, -52.6), (-67.9, -49.2), (-67.9, 78.2), (-126.2, 78.2), (-128.4, 75.2)]), x, x+w, 'paint', .5, 3) for x, w in ((-70, 5), (-39.5, 3), (8.4, 3), (74.4, 5))]
    P += [F(rr(-36, -24, 8, 62, 4), -134.8, -126, 'frame', 1.2, 4), F(rr(-31, -19, 3, 57, 3), -135.2, -134, 'dark', .3)]+[F(rr(-28, -14+i*7.6, 0, -10.6+i*7.6, 1.6), -135.7, -134.8, 'frame', .35, 3) for i in range(9)]
    P += [F(rr(16, 8, 38, 30, 11), -129.6, -126.6, 'frame', .6, 3), F(rr(19, 11, 35, 27, 8), -130.4, -129, 'lamp', .3), F(rr(-62, 20, -46, 60, 2), -128.8, -126.8, 'frame', .5, 3), F(rr(-59, 24, -49, 56, 1), -129.4, -128.4, 'dark', .2)]+[bolt((x, -127.6, z), (0, -1, 0), 1.3, .9) for x in (-64, -44, 14, 71) for z in (-22, 66)]
    P += [F(rr(44, -16, 68, 20, 2), -128.8, -126.8, 'paint', .5, 3), F(rr(50, -8, 62, -4, 1.6), -130.2, -128.4, 'steel', .4)]+[W(rr(-120+i*9, -20, -115+i*9, 40, 2), 78.6, 79.8, 'dark', .25) for i in range(5)]+[W(rr(-120, 50, -78, 70, 3), 78.4, 80, 'frame', .5, 3)]
    # valve block behind the cabinet and the pipes to the bottles
    P += [F(rr(-6, 27, 26.8, 77, 2), -68.4, -60.6, 'dark', .6, 3)]+[tube_path(bend(p, 10), 3.2, 'steel', 20) for p in ([(-88, -66, -16), (-88, -66, -14), (-64, -66, -14)], [(10, -66, 60), (10, -44, 60), (10, -30, 36)], [(20, -64, 70), (20, 40, 70), (20, 66, 34)], [(-2, -64, 66), (-2, 14, 66), (-2, 25, 0), (-2, 25.7, -44)])]
    P += [tx([(7, x), (7.6, x+1), (7.6, x+6), (7, x+7)], 'frame', -64.6, -16, 40) for x in (-80, 78, 88)]+[tx([(5.2, 78), (5.2, 95.1)], 'steel', -64.6, -16, 40)]
    return join('ceilingtanks', flat(P))
def TANKS_():
    o = lambda y, z: [(y+47*math.cos(a), z+47*math.sin(a)) for a in round_(8, .39)]; return [(o(y, z), -96, 106) for y, z in ((25.7, -89.2), (-22.5, -10.2), (72.8, -11.2))]+[([(-134.8, -26), (-113, -52.8), (-68, -52.8), (-68, 78.3), (-134.8, 70)], -70, 79.3)]
TANKS = TANKS_()

# ---- long display hanging from a ceiling, readable from both sides ----
SA, SB = Vector((0, -11.77, -32.27)), Vector((0, -1.02, -13.65)); SN = Vector((0, 18.62, -10.75)).normalized()   # normal of the front, down into the room
def sign_gui():
    for m, s, a, b in (('', 1, 47.6, -47.6), ('2', -1, -47.6, 47.6)):
        p = [tuple(q+Vector((x, 0, 0))+SN*s*.62) for q, x in ((SA, a), (SA, b), (SB, b), (SB, a))]; yield (GUI+m, *p, UV4)
def ceiling_sign():
    M = frame_at(tuple((SA+SB)/2), (-1, 0, 0), tuple(SB-SA)); h = (SB-SA).length/2; P = []
    f = slab('rim', rr(-49, -h-1, 49, h+1.2, .8), -.95, .95, 'frame', 0); cut(f, slab('c', rr(-47.75, -h-.1, 47.75, h+.1, .2), -3, 3, 'dark', 0)); P += moved([bevel(f, .25, 3, 30), slab('glass', rr(-48, -h-.3, 48, h+.3, .2), -.45, .45, 'screen', .02, 1)]+[bolt((x, y, s*.95), (0, 0, s), .28, .15) for s in (-1, 1) for x in (-48.4, -16, 16, 48.4) for y in ((-h-.55, h+.65) if abs(x) < 20 else (-h+2, h-2))], M)
    # housing along the ceiling, notch in the middle for the cables, ribs, cooling slits
    b = W(ccw([(-2.6, 0), (2.6, 0), (2.6, -10.9), (1.6, -13), (.2, -13.9), (-3.2, -12.0), (-3.2, -10.8), (-2.6, -9.6)]), -47.6, 47.6, 'paint', 0); cut(b, F(ccw([(-10.9, 1), (-10.9, 0), (-5.9, -2.5), (5.9, -2.5), (10.9, 0), (10.9, 1)]), -5, 5, 'dark', 0)); P += [bevel(b, .35, 3, 30)]
    for y, d in ((-2.6, -1), (2.6, 1)):
        s = lambda w: sorted((y-d*.2, y+d*w)); P += [F(rr(k*30-13, -8.6, k*30+13, -2, .6), *s(.35), 'frame', .15) for k in (-1, 1)]+[F(rr(k*30-10+i*2.6, -7.4, k*30-8.6+i*2.6, -3.4, .5), *s(.55), 'dark', .1, 1) for k in (-1, 1) for i in range(8)]+[bolt((x, y+d*.05, z), (0, d, 0), .4, .25) for x in (-45.6, -15.2, 15.2, 45.6) for z in (-1.6, -9)]+[F(rr(-9, -8.6, 9, -4.4, .5), *s(.3), 'dark', .1), F(rr(-7.8, -7, -5.4, -6, .3), *s(.5), 'accent', .06, 1), F(rr(-4.6, -7, 7.8, -6, .3), *s(.5), 'steel', .06, 1)]
    P += [tube_path(bend([(x, 0, .2), (x, 0, -1.4), (x*1.8, .4, -3)], .9), .55, 'rubber') for x in (-2.4, 0, 2.4)]
    # clamps at the ends hold the glass
    P += both_x([W(ccw([(-2.7, 0), (2.7, 0), (2.7, -11.2), (1.6, -13.4), (-1.0, -17), (-2.6, -20.2), (-4.8, -21.2), (-7, -20), (-7.3, -17.6), (-4.9, -13.6), (-2.7, -9.6)]), 45.2, 48.9, 'frame', .45, 3), W(rr(-1.7, -10, 1.7, -2, .5), 48.7, 49.3, 'dark', .15), bolt((48.9, -4.4, -17.4), X, .8, .4), bolt((48.9, 0, -11.4), X, .5, .3)])
    return join('ceilingsign', flat(P))
SIGN = [((-48, -2.6, -12.5), (48, 2.6, 0)), ([(-12.6, -32), (-11, -32.8), (1.6, -13.4), (-3.2, -12)], -49, 49)]

# ---- teleporter console: foot against the wall, leaning head, round drum on one side, box on the other ----
TG = [(9.64, 40.38, 55.28), (-12.36, 40.38, 55.28), (-12.36, 34.44, 75.62), (9.64, 34.44, 75.62)]
def tele_gui(): yield (GUI, *TG, UV4)
def tele_console():
    a = [(-18.9, 0), (16.1, 0), (16.1, 20.5), (13.6, 22), (-16.4, 22), (-18.9, 20.5)]; c = [(-23.4, 0), (20.6, 0), (20.6, 20.5), (8.8, 31), (-11.5, 31), (-23.4, 20.5)]; R = lambda q, z: [(x, y, z) for x, y in ccw(q)]; P = []
    P += [H(ccw(a), 0, 8, 'paint', .5, 3), bevel(loft('collar', [R(a, 7), R(c, 12.5), R(c, 22.5), R(a, 28)], 'paint'), .5, 3, 25), H(ccw(inset(ccw(a), -.6)), 0, 2.2, 'frame', .3)]
    P += [W([(0, 27), (22, 27), (22, 34), (0, 40.4)], -18.9, 16.1, 'frame', .4, 3), W([(20, 0), (26.8, 0), (28.2, 5), (26.4, 10), (25, 12.5), (26, 24), (28.6, 27.8), (34.6, 31.4), (22, 36)], -9.4, 6.6, 'frame', .4, 3)]
    P += [W([(27, .8), (27.4, .8), (28.8, 5), (27.4, 9), (26.8, 9)], -7.6, 4.8, 'dark', .12)]
    for s, x0 in ((-1, -23.4), (1, 20.6)): P += [W(rr(2, 13.6, 18.6, 21.4, 1), *sorted((x0-s*.3, x0+s*.5)), 'frame', .25)]+[W(rr(3.6+i*2.9, 14.8, 5.4+i*2.9, 20.2, .7), *sorted((x0+s*.3, x0+s*.9)), 'dark', .2) for i in range(5)]
    M = frame_at((-1.35, 31, 17.5), (-1, 0, 0), Z); P += moved([slab('sill', rr(-9.4, -4, 9.4, 4, .8), -.3, .5, 'dark', .15)]+moved(C.faders(8, 6, 5), T_((-4.6, 0, .4)))+moved(C.keys(8, 6, 5, 4, 3), T_((4.6, 0, .4))), M)
    # head
    n = Vector((0, 20.34, 5.94)).normalized(); up = Vector((0, -5.94, 20.34)).normalized(); m = sum((Vector(p) for p in TG), Vector())/4; M = frame_at(tuple(m), (-1, 0, 0), tuple(up))
    b = W([(0, 39.6), (22, 33), (30, 41), (38.6, 51), (36.6, 58), (30.6, 77.6), (26, 76.6), (1, 43)], -18.4, 15.6, 'paint', 0); cut(b, *moved([slab('c', rr(-12, -11.6, 12, 11.6, .8), -1.4, 9, 'dark', 0)], M)); P += [bevel(b, .7, 3, 30)]
    P += moved([slab('glass', rr(-12.2, -11.8, 12.2, 11.8, .8), -1.5, -.4, 'screen', .03, 1)]+C.bezel(23.2, 22.4, 1.2, .9)+C.corners(29, 27, .3, .4), M)
    P += moved([slab('tray', rr(-13, -17.4, 13, -13.6, .6), -2.6, -.2, 'frame', .25)], M)+[W([(12.6, 65.2), (14.4, 64.6), (28, 71.4), (26.2, 74)], -9.4, 6.6, 'frame', .4, 3)]
    P += [W([(6, 47), (24, 70), (22.6, 71.4), (4.6, 48.4)], x, x+4.4, 'frame', .3) for x in (-16, 8.8)]
    M2 = frame_at((-1.4, 12.4, 57.6), (1, 0, 0), (0, 25, 33)); P += moved([slab('vent', rr(-7.6, -12, 7.6, 10, 1), -1.4, .8, 'frame', .3, 3)]+[slab('slit', rr(-6, -10+i*2.6, 6, -8.6+i*2.6, .6), .6, 1.0, 'dark', .12) for i in range(7)], M2)
    # drum with a finned rim, box with a lamp, both on short necks
    for x0, x1 in ((-20.5, -17.4), (14.8, 19)): P += [tx([(4.4, x0), (4.4, x1)], 'steel', 26.5, 58, 40)]
    P += [tx([(9.4, 18), (10.1, 18.8), (10.1, 32.2), (9.4, 33)], 'paint', 26.3, 57.7, 72, .25), tx([(8.4, 32.6), (8.1, 34.2), (7.4, 34.9), (.01, 34.9)], 'frame', 26.3, 57.7, 72, .2), tx([(4.6, 34.6), (4.4, 35.4), (.01, 35.4)], 'lamp', 26.3, 57.7, 48, .15)]+[tx([(10.5, x), (10.5, x+.8)], 'frame', 26.3, 57.7, 72, .12) for x in (20, 21.8, 23.6, 28.6, 30.4)]+[bolt((34.7, 26.3+6.2*math.cos(t), 57.7+6.2*math.sin(t)), X, .55, .4) for t in round_(8)]
    u = Vector((0, 14.7, -8.4)).normalized(); Mb = frame_at((-37, 26.6, 58.4), tuple(-u), tuple(Vector((-1, 0, 0)).cross(-u)))
    P += moved([slab('box', rr(-8.5, -7.5, 8.5, 7.5, 1), -17, -.2, 'paint', .6, 3), slab('lid', rr(-7.2, -6.2, 7.2, 6.2, .8), -.6, 1.7, 'frame', .4, 3), slab('pane', rr(-5.4, -.4, 5.4, 4.4, .5), 1.5, 2, 'dark', .1), slab('light', rr(-5, -4.6, -1.4, -2.2, .4), 1.5, 2.2, 'accent', .12), slab('plate', rr(-.4, -4.6, 5.2, -2.2, .4), 1.5, 2, 'steel', .1)]+[slab('rib', rr(-8.9, -7.9, 8.9, 7.9, 1), z, z+1, 'frame', .2) for z in (-15, -9, -3)]+[bolt((x, y, 1.7), Z, .4, .25) for x in (-6.4, 6.4) for y in (-5.4, 5.4)], Mb)
    P += [tube_path(bend(p, 3), .6, 'rubber') for p in ([(-28, 20, 50), (-28, 10, 44), (-21, 8, 34), (-19, 8, 27)], [(24, 22, 49), (24, 12, 42), (19, 9, 34), (17, 9, 27)])]
    return join('telegui', flat(P))
TELE = [((-23.4, 0, 0), (20.6, 28, 34)), ([(0, 34), (30, 34), (38.6, 51), (30.6, 77.6), (26, 76.6), (0, 42)], -18.4, 15.6), ((-38.9, 15.5, 47.6), (-18, 37.7, 69)), ((15, 16, 47.6), (35, 36.4, 68))]
