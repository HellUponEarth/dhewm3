# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: the red machine that charges power cells (two cells behind doors, or one behind lids) and a plate of the bridge in Phobos 2
that folds out. moving.py puts them on the game's skeletons. Parts that hide inside others while they rest are built beside the model,
because build.py throws hidden faces away; moving.py brings them back: lids stand 100 units to +x, struts 60 units above the plate."""
from tumbler import *

RED = 24.0
def round_(q, m, e=.3, n=120): return lathe(q, (0, 0, 0), Z, m, e, n)
def on(a, w, y0, y1, h0, h1, m, e=.25, c=1.2, segs=2): return patch(a, w, y0, y1, RED, 0, h0, h1, m, e, c, segs)
FRONT = [(-15.2, -10), (-15.2, -21.5), (-14.2, -24.6), (-12, -26.4), (-9.6, -27), (9.6, -27), (12, -26.4), (14.2, -24.6), (15.2, -21.5), (15.2, -10)]

def shell(sides):
    b = round_([(.3, 0), (19.8, 0), (20.6, .4), (23.6, 4.6), (24, 5.6), (24, 34.6), (23.4, 35), (23.4, 35.7), (24, 36.1), (24, 57.2), (23.4, 57.6), (23.4, 58.3), (24, 58.7), (24, 71.8), (23.5, 73.2), (20.3, 78), (19.2, 79), (14.6, 81.1), (13.4, 81.5), (.3, 81.5)], 'paint', .35)
    cut(b, box_((-15, -30, 12.1), (15, -11.4, 49.9)))
    for s in sides: cut(b, box_(*[(min(s*15.6, s*30), -12, 11), (max(s*15.6, s*30), 12, 30.2)]))
    return [b]
def box_(a, b): return Wx([(a[1], a[2]), (b[1], a[2]), (b[1], b[2]), (a[1], b[2])], a[0], b[0], 'dark', 0)
def front():
    r = lambda k, z: [(x*k, -12+(y+12)*k, z) for x, y in FRONT]; P = [bevel(loft('chin', [r(.84, .2), r(1, 4), r(1, 11.6)], 'paint'), .5, 3, 20), bevel(loft('brow', [r(1, 50.4), r(1, 72.4), r(.8, 76.4)], 'paint'), .7, 3, 20)]
    for z0, z1 in ((11.2, 14.7), (47.3, 50.8)): P.append(Hz([(x*1.0, y) for x, y in inset(FRONT, .9)], z0, z1, 'frame', .35, 3))
    # brow: one calm plate with a sunk seam around it and four screws, off the middle a grab handle
    P += [Fy(rr(-10.2, 53.4, 10.2, 70.2, 1.6), -27.5, -26, 'paint', .4, 3), *screws([(x, -27.5, z) for x in (-8.9, 8.9) for z in (54.8, 68.8)], (0, -1, 0), .55), Fy(rr(-8.6, 5, 8.6, 9.6, .9), -27.4, -26.2, 'paint', .35, 2)]
    P += [sweep([(-7, -26.8, 57), (-7, -29, 57.4), (-7, -29, 61.6), (-7, -26.8, 62)], .42, 'steel', n=14)]
    return P
def cells(xs):
    """round hollows for the cells, a seat below and a contact above each"""
    b = Hz([(-14.9, -17.2), (14.9, -17.2), (14.9, -9), (-14.9, -9)], 14.4, 47.6, 'frame', .2, 2); P = [b]
    for x in xs:
        cut(b, lathe([(.02, 10), (5.9, 10), (5.9, 52), (.02, 52)], (x, -18, 0), Z, 'frame', 0, 48))
        P += [lathe([(2.2, 14.2), (5.6, 14.2), (5.6, 15.1), (5, 15.4), (2.8, 15.4), (2.2, 15)], (x, -18.2, 0), Z, 'steel', .12, 48), lathe([(1.2, 45.2), (3.6, 45.2), (4.4, 46.2), (4.4, 47.6), (1.2, 47.6)], (x, -18.2, 0), Z, 'steel', .15, 40)]
        P += [Fy(rr(x-2.2, z, x+2.2, z+1.2, .3), -12.9, -11.8, 'dark', .1) for z in (22, 38)]
    return P
def arm(s):
    """side arm with its red shield, folded out: s = -1 left, 1 right"""
    P = []; q = lambda a, b: sorted((s*a, s*b))
    # collar round the opening, with a sloping hood
    c = [(-13.9, 9.6), (13.9, 9.6), (13.9, 28.4), (11, 33.6), (-11, 33.6), (-13.9, 28.4)]; o = Wx(c, *q(15.8, 25.9), 'paint', .7, 3); cut(o, Wx(rr(-11.6, 11.4, 11.6, 29.8, 2), *q(10, 30), 'dark', 0)); P.append(o)
    P.append(Wx(rr(-12.6, 10.4, 12.6, 30.8, 1), *q(14.2, 15.9), 'dark', .2))
    # two upright motors and the gear block between them
    for y in (-8, 8): P += [lathe([(.05, 11), (3.2, 11), (3.5, 11.5), (3.5, 21), (3.1, 21.6), (3.1, 22.6), (3.7, 23.2), (3.7, 27.4), (2.6, 29.2), (.05, 29.4)], (s*19.4, y, 0), Z, 'frame', .25, 40), lathe([(3.4, 15), (3.9, 15), (3.9, 16.4), (3.4, 16.4)], (s*19.4, y, 0), Z, 'steel', .12, 40)]
    P += [Wx(rr(-5.3, 11.2, 5.3, 29.8, 1.6), *q(15.7, 25.2), 'frame', .8, 3), Wx(rr(-4.6, 12.6, 4.6, 28.6, 1.4), *q(25, 26.4), 'steel', .3, 2)]
    # the arm: a cheek with a round end, a bearing on both faces
    a = [(math.cos(t)*6.6, math.sin(t)*6.6) for t in np.linspace(-math.pi/2, math.pi/2, 24)]; pts = [(31.4+x, 20.8+z) for x, z in a]+[(25.6, 27.4), (25.6, 14.2)]; P.append(Fy(ccw([(s*x, z) for x, z in pts]), -4.2, 4.2, 'frame', .6, 3))
    for d in (-1, 1): P += [lathe([(.05, 0), (4.6, 0), (4.6, .5), (4, .8), (2.8, .8), (2.8, .35), (2.2, .35), (2.2, 1.1), (.05, 1.1)], (s*31.6, d*4.1, 20.8), (0, d, 0), 'accent', .1, 48)]
    # shield: bent plate, a lip along its edge, ribs inside
    R0 = 25.6; at = lambda y, r: (s*(17.4+math.sqrt(max(r*r-y*y, 0))), y); arc = lambda r, w: [at(y, r) for y in np.linspace(-w, w, 25)]
    ring = lambda w0, w1, r0, r1: ccw(arc(r0, w0)+arc(r1, w1)[::-1]); P.append(Hz(ring(13.1, 12.8, R0, R0-1.7), 11, 29.4, 'paint', .45, 3))
    P += [Hz(ring(9.6, 9.6, R0+.45, R0-.4), 13.6, 24.2, 'paint', .3, 2), Hz(ring(4.6, 4.6, R0+.75, R0), 25.2, 27.2, 'steel', .15, 2)]
    P += [Hz(ring(11.4, 11.2, R0-1.4, R0-2.6), z, z+1.3, 'frame', .2, 2) for z in (13, 26)]+[Wx(rr(-1.9, 14.1, 1.9, 27.3, .6), *q(37, 41.6), 'steel', .3, 2)]
    return flat(P)
def shut(s):
    """the other side of the small machine: its shield lies in the collar"""
    P = []; q = lambda a, b: sorted((s*a, s*b)); c = [(-13.9, 9.6), (13.9, 9.6), (13.9, 28.4), (11, 33.6), (-11, 33.6), (-13.9, 28.4)]
    return [Wx(c, *q(15.8, 25.6), 'paint', .7, 3), Wx(rr(-11.4, 11.6, 11.4, 29.4, 2.2), *q(25, 26.3), 'paint', .5, 3), Wx(rr(-3.8, 25.2, 3.8, 27, .4), *q(26, 26.8), 'steel', .15, 2)]
def back(): 
    """pale pads behind, a service hatch and a data plate on one side only"""
    P = [on(90, 38, 62.2, 70.2, -.6, .9, 'accent', .5, 2.4, 3), on(90, 41, 60.8, 71.4, -.6, .35, 'frame', .2, 2.8)]
    for x in (-15, -5, 5, 15): P += [on(90+math.degrees(x/RED), 1.7, 65.4, 67.1, .5, 1.2, 'steel', .12, .8)]
    pad = [(-7.8, 8.6), (7.8, 8.6), (7.8, 14.6), (6, 16.4), (6, 20.6), (7.8, 22.4), (7.8, 29.4), (-7.8, 29.4), (-7.8, 22.4), (-6, 20.6), (-6, 16.4), (-7.8, 14.6)]
    P += moved(wrap([Hz(ccw(pad), -.6, 1.0, 'accent', .5, 3)], [(RED, 0), (RED, 400)], RED, step=4), R(90, 'Z'))+[on(90, 21, 6.6, 31.4, -.6, .3, 'paint', .25, 2.6)]
    P += [on(90+a, 1.9, z, z+1.9, .7, 1.4, 'steel', .15, .9) for a in (-13, 13) for z in (10.6, 25.4)]
    P += [on(90, 30, 48, 53.6, -.6, .35, 'paint', .2, .6)]
    for a, w in ((22, 13), (158, 13)): P += [on(a, w, 59.6, 70.6, -.6, .55, 'frame', .3, 1.4), on(a, w-3.6, 61.2, 69, .3, .9, 'dark', .25, .9), on(a, w, 43, 54.6, -.6, .55, 'frame', .3, 1.4)]
    P += [on(22, 6.6, 46, 51.6, .3, 1.1, 'paint', .3, .8), on(158, 6.6, 46, 51.6, .3, 1.1, 'paint', .3, .8), on(-14, 3.2, 62, 68, -.6, .5, 'steel', .15, .5), on(-14, 1.3, 63, 67, .3, 1.2, 'dark', .15, .4)]
    return flat(P)+[round_([(.02, 81.2), (12.2, 81.2), (12.6, 81.7), (12.2, 82.2), (4, 83.3), (.02, 83.4)], 'accent', .2, 96), round_([(23.6, 73), (24.5, 72.2), (24.5, 71.2), (23.6, 70.8)], 'paint', .1)]
def coat(p, c, up=0):
    """warning stripes on a band behind and above the two doors, worn by hand height"""
    from skin import lin
    a = np.degrees(np.arctan2(p[:, 1], p[:, 0])); r = np.hypot(p[:, 0], p[:, 1]); z = p[:, 2]-up
    band = (z > 48.2) & (z < 53.4) & (abs(a-90) < 35) & (r > 23.5); s = ((np.radians(a)*24+z)/2.6) % 2 < 1
    c = np.where(band[:, None], np.where(s[:, None], lin(150, 124, 76), lin(38, 34, 32)), c); return c
DOOR = [(21.4, -32.6), (22.8, -32.6), (22.8, -22.6), (21.9, -20.1), (18.9, -17.9), (14.1, -17.6), (14.1, -19.1), (18.2, -19.3), (20.6, -20.8), (21.4, -23)]
def door(s):
    f = lambda q: ccw([(s*x, y) for x, y in q]); P = [Hz(f(DOOR), 12.4, 49.6, 'steel', .3, 2)]
    P += [Hz(f([(22.6, -31.6), (23.2, -31.6), (23.2, -24), (22.6, -24)]), 14.4, 47.6, 'accent', .15, 2)]+[Hz(f([(20.7, -30.8), (21.6, -30.8), (21.6, -24.4), (20.7, -24.4)]), z, z+1.2, 'frame', .15, 2) for z in (15, 30.4, 45.8)]
    return P
def duo(): return join('cellgen_duo', flat([shell((-1, 1)), front(), cells((-6.8, 6.8)), arm(-1), arm(1), back(), door(-1), door(1)]))
def solo():
    P = flat([shell((-1,)), front(), cells((0,)), arm(-1), shut(1), back()])
    for s in (-1, 1): P += [Hz(ccw([(s*7.4, -26.4), (s*9.8, -26.4), (s*13.8, -23.6), (s*14.8, -21.2), (s*14.8, -12), (s*7.4, -12)]), 14.2, 47.8, 'steel', .4, 3), Fy(rr(min(s*8.3, s*9.7), 17, max(s*8.3, s*9.7), 45, .3), -26.8, -26, 'dark', .12)]
    # two lids that meet in the middle
    for z0, z1 in ((3.4, 12), (47.4, 73)): P += moved([Fy(rr(-7.3, z0, 7.3, z1, .5), -25.5, -23, 'steel', .3, 2), Fy(rr(-6, z0+1.6, 6, z1-1.6, .8), -26, -25.2, 'frame', .25, 2)], T(100, 0, 0))
    return join('cellgen_solo', moved(P, T(0, 0, 3.5)))

# --- plate of the folding bridge: x along the arm, z up ---------------------------------------------------------------------------------------------------
OUT = [(46.6, -31.6), (60.2, -53), (153.8, -43.3), (165.7, -27.2), (165.7, 27.2), (153.8, 43.3), (60.2, 53), (46.6, 31.6)]
def plate():
    f = Hz(OUT, -4.1, 3.8, 'paint', .7, 3); cut(f, Hz(inset(OUT, 7.6), -9, 9, 'dark', 0)); P = [f]
    for z0, z1 in ((-2.9, -1.6), (.9, 2.2)):   # a tread above and below a dark core
        t = Hz(inset(OUT, 7.2), z0, z1, 'frame', .2, 2); g = []
        for k in range(17): x = 74+k*4.4; w = 15 if 4 <= k <= 12 else 8.5; g += [Hz(rr(x-1.25, y0, x+1.25, y1, 1.1, 4), z0-2, z1+2, 'dark', 0) for y0, y1 in ((-w-9, -1.2), (1.2, w+9))]
        cut(t, *g); P.append(t)
    P.append(Hz(inset(OUT, 7), -1.7, 1, 'dark', .1))
    for s, z in ((1, 2.1), (-1, -2.8)):   # corner pads, screws, a stop at the arm's end
        a, b = sorted((z, z+s*.7)); P += [Hz(ccw(q), a, b, 'steel', .22, 2) for q in ([(64, 27), (88, 27), (88, 34), (66, 41.5), (61, 33)], [(64, -27), (88, -27), (88, -34), (66, -41.5), (61, -33)], [(128, 27), (147, 27), (152, 30), (146, 34.4), (128, 34.4)], [(128, -27), (147, -27), (152, -30), (146, -34.4), (128, -34.4)])]
        P += [bolt((x, y, 3.8 if s > 0 else -4.1), (0, 0, s), 1.15, .7, 'steel', 'hex') for x, y in ((53.4, 32.6), (53.4, -32.6), (64, 48), (64, -48), (150, 39.6), (150, -39.6), (161.5, 25), (161.5, -25))]
    # rollers that catch the next plate
    for y in (-18, 18):
        P += [Fy([(158, -3.9), (165.6, -3.9), (167.6, -2.6), (169.3, .4), (167.6, 3.4), (165.6, 4.6), (158, 4.6)], y-2.6, y+2.6, 'accent', .4, 3)]+[Fy([(160, -4.6), (166, -4.6), (169, -2), (170, .4), (169, 2.8), (166, 5.2), (160, 5.2)], *sorted((y+d*2.5, y+d*3.7)), 'dark', .35, 2) for d in (-1, 1)]+[bolt((165.6, y+d*3.6, .4), (0, d, 0), 1.1, .6, 'steel', 'hex') for d in (-1, 1)]
    # arm: foot, neck and fork; the pin turns with the plate
    P += [Fy([(-5.4, -2.8), (-2.6, -5.8), (2.8, -5.8), (5.4, -3.4), (9.4, .9), (9.4, 7.8), (5.4, 10.2), (-5.4, 10.2)], -13.1, 13.1, 'frame', .9, 3), Hz(rr(-3.4, -10.4, 6.6, 10.4, 1.4), 9.8, 11, 'steel', .3, 2)]+[bolt((x, y, 10.9), Z, 1.05, .7, 'steel', 'hex') for x in (-1.4, 4.6) for y in (-8, 8)]
    P += [Hz([(5, -4.2), (30, -4.2), (34, -8), (37, -8), (40, -4.6), (43, -4.6), (43, 4.6), (40, 4.6), (37, 8), (34, 8), (30, 4.2), (5, 4.2)], -3.5, 3.4, 'frame', .6, 3), Hz(rr(10.6, -2.4, 28.4, 2.4, .8), 3, 4, 'paint', .25, 2), Hz(rr(10.6, -2.4, 28.4, 2.4, .8), -4.1, -3.2, 'dark', .25, 2)]
    P += [Fy([(40, -3.5), (56, -3.5), (58.6, -1.6), (58.6, 1.2), (54, 3.4), (40, 3.4)], *sorted((d*4.6, d*8)), 'frame', .5, 3) for d in (-1, 1)]
    P += [bevel(cyl('pin', (54.4, -9, -.3), (0, 1, 0), 1.8, 18, 32, 'steel'), .3, 2), Fy([(47, -3), (60, -3), (60, 2.6), (47, 2.6)], -3.8, 3.8, 'steel', .5, 3)]
    # struts that slide out towards the next plate, kept above the model until moving.py puts them in
    S = [bevel(cyl('strut', (121, y, -1), (1, 0, 0), .98, 46, 20, 'steel'), .2, 2) for y in (-18, 18)]
    for y in (-36.5, 36.5): S += [Hz(rr(120.4, y-1.4, 145.8, y+1.4, 1.3, 5), -1.9, -.1, 'steel', .2, 2)]
    return join('bridge_plate', flat(P)+moved(S, T(0, 0, 60)))
