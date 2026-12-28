# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Folded service arm that hangs from the ceiling of Mars City's reception. Right half, mirrored at x = 0; front is +y"""
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from supplies import soft
from airlock import bolt, halve

def side(q, w0, w1, m, e=.2, s=2, tp=0):
    """plate with the side view q in y, z, from x = w0 to w1; tp makes its outer face smaller"""
    o = loft('s', [[(x, y, z) for y, z in (inset(q, tp) if tp and x == w1 else q)] for x in (w0, w1)], m); return bevel(o, e, s, 30) if e else o
def plan(z, w, back, nose, r, n=14):
    """floor plan with a round front: half width w, front end at y = nose, rounding r long"""
    f = [(w*math.cos(a)**.8, nose-r+r*math.sin(a)) for a in [math.pi/2*i/n for i in range(n)]]; f = f+[(0, nose)]+[(-x, y) for x, y in f[::-1]]; return [(x, y, z) for x, y in [(-w, back), (w, back)]+f]
def rod(a, b, r, m='steel', n=20, e=.12): a, b = Vector(a), Vector(b); return bevel(cyl('rod', a, b-a, r, (b-a).length, n, m), e, 1)
box = lambda y0, z0, y1, z1, r=.6: rr(y0, z0, y1, z1, r)

def arm():
    P = []
    # ceiling rail with a dark groove and clips
    rail = loft('rail', [plan(z, w, -73, f, 27) for z, w, f in ((56.6, 34.2, 74.6), (73.4, 34.2, 75.6))], 'frame'); g = loft('g', [plan(z, 40, -80, 82, 27) for z in (59.4, 61.0)], 'dark'); cut(g, loft('i', [plan(z, 33.2, -90, 74, 27) for z in (58, 63)], 'dark')); cut(rail, g); P.append(bevel(rail, .5, 3, 34))
    P.append(bevel(loft('skirt', [plan(z, w, -70, f, 24) for z, w, f in ((49.2, 29.4, 69.8), (54.8, 33.4, 74.0), (56.8, 33.4, 74.0))], 'frame'), .25, 2, 24))
    for y in (-37, 17.6):
        P.append(side([(y-9.5, 57.4), (y+9.5, 57.4), (y+9.5, 63), (y+7.4, 66.4), (y-7.4, 66.4), (y-9.5, 63)], 33.6, 35.6, 'frame', .4, 3, .5)); P.append(side(box(y-6, 59.2, y+6, 61.8, .8), 35.2, 36.4, 'steel', .25)); P += [bolt((35.6, y+a, 64.4), X, .7, .4) for a in (-5.4, 0, 5.4)]
    P += [bolt((34.2, y, 69.6), X, .8, .4) for y in (-66, -52, -22, -4, 34, 48)]+[side(box(y-3.4, 67.2, y+3.4, 71.8, .5), 33.8, 34.7, 'steel', .15) for y in (-59, 40)]
    # rear upright: thick U plate with a rolled edge, two latches, a cable run
    def u(w, r, zc=-40.8, top=57): return [(w, top)]+[(r*math.cos(a), zc+r*1.0*math.sin(a)) for a in [-math.pi*i/28 for i in range(29)]]+[(-w, top)]
    P.append(bevel(loft('back', [[(x, y, z) for x, z in u(k, k)] for y, k in ((-73, 34), (-64.6, 34), (-56, 28.4))], 'frame'), .6, 3, 30))
    for z in (-21.5, -45): P += [side(box(-71.4, z-3.2, -60.6, z+3.2, 2.4), 33, 35, 'frame', .35, 3), rod((34.6, -66, z), (36, -66, z), 1.7), side(box(-66, z-.5, -61.6, z+.5, .3), 34.8, 35.8, 'steel', .12)]
    P += [bolt((34, -69, z), X, .7, .4) for z in (48, 34, 14, -4)]+[side(box(-70.6, 2, -65.4, 30, .8), 33.6, 34.6, 'frame', .2)]+[side(box(-69.4, z, -66.6, z+1.1, .4), 34.4, 34.8, 'dark', .06, 1) for z in range(5, 28, 3)]
    # cover: painted shell, swept front, narrower below
    q = [(-55.6, 50), (71, 50), (71, 14.4), (66.4, -1), (65, -34.6), (40.5, -36.2), (35.4, -51.6), (30.2, -55.4), (24.4, -52), (18.6, -32), (-10, -2.6), (-17.6, -4.4), (-27, -16.6), (-55.6, -11)]
    c = loft('cover', [[(x, y, z) for y, z in q] for x in (-40, 40)], 'paint'); cut(c, loft('plan', [plan(z, w, -80, f, r) for z, w, f, r in ((-60, 23.4, 63.8, 16), (-34, 23.4, 63.8, 16), (-3, 23.6, 64.6, 17), (13, 28.2, 68.6, 21), (52, 28.2, 68.8, 21))], 'paint'), op='INTERSECT')
    pk = side(box(-24.4, 3.6, -1.6, 42, 3), 27.2, 40, 'dark', 0); pk2 = side(box(-51.4, 36, -36.6, 45.6, 1.4), 26.6, 40, 'dark', 0); seam = [side(box(a, -60, a+.45, 60, .1), 27.6, 40, 'dark', 0) for a in (-29.8, 42)]+[side(box(-60, 17.8, -29.8, 18.25, .1), 27.6, 40, 'dark', 0)]
    cut(c, pk, pk2, *seam); P.append(bevel(c, .55, 3, 30))
    # hatches
    P += [side(box(-22.6, 5.4, -3.4, 40.2, 2.4), 26, 28.7, 'frame', .45, 3), side([(-16.6, 17), (-9.4, 17), (-13, 11.6)], 28.4, 28.95, 'dark', .1, 1), side(box(-18, 32.4, -8, 36.4, 1), 28.2, 29.5, 'steel', .3, 3), side([(-14.8, 40), (-11.2, 40), (-11.2, 48.8), (-14.8, 48.8)], 27.8, 29.0, 'steel', .25), side([(-14.6, -2.6), (-11.4, -2.6), (-11.4, 5.4), (-14.6, 5.4)], 27.6, 28.8, 'steel', .25)]
    P += [bolt((28.7, y, z), X, .65, .35) for y in (-20.6, -5.4) for z in (7.4, 23, 38)]+[side(box(-50.2, 37.2, -37.8, 44.4, .9), 26, 27.9, 'frame', .25)]+[side(box(-48.4, 38.2+1.55*k, -39.6, 39.1+1.55*k, .35), 27.7, 28.15, 'dark', .06, 1) for k in range(4)]
    P += [bolt((28.2, y, z), X, .6, .35, 'steel', 'socket') for y, z in ((3.4, 2.4), (9.6, 8), (14.6, 3.2), (20, 44), (38, 44), (38, 22), (4, 44), (-33, 44), (-33, 22), (-53, 22), (-53, 14), (-33, 14))]
    # stickers: plates with colour fields, no lettering because the two sides are mirror images
    P += [side(box(y0, z0, y1, z1, .3), 28.0, 28.34, m, .04, 1) for y0, z0, y1, z1, m in ((-51.6, 8.4, -44, 15.6, 'lamp'), (-42.8, 8.4, -34.2, 15.6, 'lamp'), (-51.6, 3.4, -34.2, 7.4, 'frame'), (-51.6, -6, -34.2, 2.4, 'accent'))]+[side([(-47.8, 9.4), (-45.0, 12), (-47.8, 14.6), (-50.6, 12)], 28.2, 28.45, 'dark', .03, 1), side([(-41, 9.8), (-36, 9.8), (-38.5, 14.2)], 28.2, 28.45, 'accent', .03, 1)]+[side(box(-50.6+4.1*k, -2.2, -47.4+4.1*k, 1.4, .2), 28.2, 28.44, 'lamp' if k % 2 else 'dark', .03, 1) for k in range(4)]+[side(box(-50.6, -5, -35.2, -3.4, .2), 28.2, 28.44, 'dark', .03, 1), side(box(-50, 4.6, -38.6, 6.2, .2), 28.2, 28.44, 'dark', .03, 1)]
    # ribs and vents on the round front
    P += [bevel(loft('rib', [plan(z, 28.7, 42.6, 69.3, 21), plan(z+1.6, 28.7, 42.6, 69.3, 21)], 'paint'), .35, 2, 30) for z in (18.6, 45.2)]
    # machinery bay behind the arm
    P += [side([(-56, 0), (14, 0), (20, -30), (4, -33), (-50, -33), (-56, -10)], -21, 21, 'dark', .5), side([(-52, -12), (-28, -17.4), (-22, -9), (-52, -7)], 20, 25.4, 'paint', .4, 3), side(box(-46.4, -27.4, -30.6, -20.4, 1.2), 20.6, 26.4, 'lamp', .5, 3), side(box(-44, -25.4, -33, -22.4, .7), 26.2, 27, 'dark', .15), side(box(-49, -31, -28.6, -18.6, 1), 20.4, 22.6, 'frame', .3)]
    # upper arm (front branch) and link, white, with pins, ribs and hoses
    arm1 = side([(-15.8, -9.8), (-9.4, -4.6), (17.4, -33), (19.6, -47.6), (12.6, -49), (10.4, -36.6)], 19.5, 26.6, 'lamp', 0); cut(arm1, side([(-9.4, -10.6), (-7.2, -9.4), (12.6, -30.6), (12, -34.6)], 25.7, 30, 'dark', 0)); P.append(bevel(arm1, .7, 3, 28)); P.append(side([(-8.6, -11.0), (-7.4, -10.6), (11.8, -31), (11.5, -33.2)], 25.2, 26.0, 'frame', .1, 1))
    link = side([(-23.4, -20.6), (-22.4, -25), (-8.8, -25.6), (3.6, -39.4), (8.4, -36), (-5.8, -20), (-9.6, -18.6)], 18, 24.2, 'lamp', 0); P.append(bevel(link, .7, 3, 28))
    P += [k for y, z, r, w in ((-12.4, -9.4, 4.6, 27.2), (14.6, -38, 5.0, 27.4), (-19.4, -22.6, 3.4, 25.2), (5.4, -37.2, 3.2, 25.2)) for k in (disc((18, y, z), X, r, w-18, 'frame', .4, 40), disc((w-.2, y, z), X, r*.72, .8, 'steel', .2, 32), disc((w+.5, y, z), X, r*.3, .4, 'dark', .08, 20))]+[bolt((27.4, 14.6+3.9*math.cos(a), -38+3.9*math.sin(a)), X, .45, .25) for a in [math.pi/3*i for i in range(6)]]
    # ram between the two
    P += [rod((23, -9, -14.2), (23, 1.6, -25.4), 1.9, 'frame', 28), rod((23, 1.4, -25.2), (23, 8.6, -32.8), 1.0)]
    # forearm: S-shaped white casting under the lug, wrist
    fore = side(soft([(9.6, -44.6), (18.6, -44), (22.6, -54.6), (31.4, -58), (36.4, -54), (40, -55.4), (39.4, -61.4), (17.6, -62.2), (12.8, -56)], .8), 0, 17.4, 'lamp', 0); P.append(bevel(fore, .8, 3, 28)); P += [side([(13, -46.4), (17, -46.2), (20.6, -56), (17.8, -59.4), (14.6, -55)], 17, 18, 'frame', .3), side(box(24, -60.4, 36, -58.6, .7), 17, 18, 'dark', .15)]
    P += [disc((-1, 28.4, -44), X, 5.2, 25.6, 'frame', .5, 44), disc((24.2, 28.4, -44), X, 3.9, 1.0, 'steel', .25, 36), disc((25, 28.4, -44), X, 1.5, .7, 'dark', .1, 24)]
    # accumulators on both sides
    P += [bevel(loft('tank', [[(15.8+r*math.cos(a), y, -45+r*math.sin(a)) for a in [math.pi/8+2*math.pi*i/48 for i in range(48)]] for y, r in ((-54, 7.4), (-53, 10.4), (-50.6, 12), (-3.4, 12), (-.8, 10.2), (.6, 7))], 'frame'), .25, 2, 24)]
    P += [bevel(cyl('band', (15.8, y, -45), Y, 12.6, 2.2, 48, 'steel'), .25, 2) for y in (-46, -29, -11)]+[bevel(cyl('cap', (15.8, .2, -45), Y, 4.4, 2.6, 32, 'steel'), .4, 2), side(box(-42, -48.6, -33, -41.4, .8), 27, 28.3, 'steel', .25), side(box(-24, -48, -15, -42, .6), 27, 28.1, 'accent', .1), side(box(-22.6, -45.6, -16.4, -44.4, .2), 27.9, 28.25, 'dark', .04, 1)]
    P += [side(box(y-1.4, -45, y+1.4, -29, .6), 10, 22, 'frame', .3) for y in (-44.9, -9.9)]
    # lamp under the machine: sockets for two tubes and a wire guard
    P += [side(soft([(-38, -57), (-29.4, -57), (-29.4, -74.2), (-38, -74.2)], 1.2), 0, 7.6, 'frame', .5, 3), side(soft([(13.0, -58), (24.4, -58), (26.8, -62), (26.8, -71), (23.6, -74.8), (13.0, -74.8)], 1.2), 0, 7.6, 'frame', .5, 3)]+[bevel(cyl('socket', (0, y, z), (0, d, 0), 2.5, 1.5, 32, 'dark'), .2, 2) for z in (-63, -70.5) for y, d in ((-29.6, 1), (13.2, -1))]+[side(box(-36, z-1.4, -31.4, z+1.4, .5), 7.3, 8.3, 'steel', .2) for z in (-71.2, -61)]+[bolt((7.6, y, z), X, .6, .35) for y in (16, 23) for z in (-61.4, -71.4)]
    P += [hose('hoop', [(0, y, -58.4), (4.4, y, -59.2), (5.6, y, -62), (5.6, y, -70.6), (4.2, y, -74.0), (0, y, -74.9)], .3, 'steel', 8, 6) for y in (-22, -15, -8, -1, 6)]+[rod((x, -29.6, z), (x, 13.4, z), .26, 'steel', 8, .04) for x, z in ((5.6, -62), (5.6, -70.6), (0, -74.9))]+[side(box(-34, -58.6, -28, -55, .5), 0, 14, 'frame', .3), side(box(-29, -58.6, 13, -57, .4), 0, 6.4, 'lamp', .3)]
    # nose: white head with a sloping plate and window
    n = [(33.6, -36), (62.4, -36), (62.4, -41.6), (45, -62.2), (40.4, -62.2), (33.6, -50)]; nose = side(n, 0, 11.2, 'lamp', 0, tp=0); P.append(bevel(nose, 1.0, 3, 28)); P.append(side([(40, -40), (56.6, -40), (56.6, -42.6), (45.4, -56), (41.4, -53)], 10.9, 12.0, 'dark', .3)); P.append(side([(41.6, -41.2), (55, -41.2), (55.2, -42.4), (45.2, -54.2), (42.6, -52.2)], 11.7, 12.3, 'screen', .1))
    d = Vector((0, 62.4-45, -41.6+62.2)).normalized(); m = Vector((0, d.z, -d.y)); o0 = Vector((0, 45, -62.2)); pl = lambda a, b, w, h0, h1, mt, e=.15: bevel(loft('p', [[tuple(o0+d*t+m*h+Vector((x, 0, 0))) for x, t in rr(-w, a, w, b, .8)] for h in (h0, h1)], mt), e, 2, 30)
    P += [pl(4, 24, 7.4, -.4, .7, 'frame'), pl(5.4, 22.6, 6, .4, 1.0, 'lamp', .1), pl(7.4, 8.6, 4.2, .9, 1.12, 'accent', .03), pl(10.4, 20.6, 4.2, .9, 1.12, 'accent', .03)]+[bolt(tuple(o0+d*t+m*.7+Vector((6.7, 0, 0))), tuple(m), .38, .2) for t in (4.8, 23.2)]
    P += [side(box(50, -36.4, 60, -28, .8), 0, 6.8, 'frame', .4)]
    # hoses
    P += [hose('h', [(24.6, -50, -6), (28.4, -47, -14), (27.4, -36, -29.6), (26.4, -24, -31.4), (26.8, -14, -30), (26.4, -8, -24)], 1.15, 'rubber', 12, 10), hose('h', [(24, -54, -8), (30, -53.4, -20), (30.4, -48, -34), (26, -47, -41)], .9, 'rubber', 10, 10), hose('h', [(27.4, 6, -30), (30, 14, -29.6), (30.4, 23, -36), (27.8, 26.4, -40)], .95, 'rubber', 12, 10), hose('h', [(16, 2.6, -45), (17, 7, -47.6), (18.6, 9.6, -55), (15, 15, -60.6)], 1.0, 'rubber', 12, 10)]
    P += [disc((27, 6, -30), Vector((1, 0, 0)), 1.7, 1.2, 'steel', .2, 6)]
    o = join('skoverhang', P); halve(o, (1, 0, 0)); return o

def tubes():
    """the two glowing tubes with the game's material, in the game's axes: the front is -x"""
    n = 16
    for z, x0 in ((-63.0, -12), (-70.5, -12)):
        for i in range(n):
            a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; q = lambda t, x: (x, 1.6*math.cos(t), z+1.6*math.sin(t)); yield ('textures/base_light/gottubelight', q(a, 28.4), q(b, 28.4), q(b, x0), q(a, x0), ((1, i/n), (1, (i+1)/n), (0, (i+1)/n), (0, i/n)))
SOLID = [((-75, -34, 49), (73, 34, 73.4)), ((57, -34, -42), (73, 34, 49)), ((57, -22, -73), (73, 22, -42)), ((-52, -28, 0), (57, 28, 49)), ((-68, -20, 0), (-52, 20, 49)), ((-65, -23, -35), (-14, 23, 0)), ((-1, -28, -57.5), (57, 28, 0)), ((-46, -17, -62), (-1, 17, -35)), ((-27, -8, -74.8), (38, 8, -57))]
