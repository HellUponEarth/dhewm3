# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The big hangar door: frame, its four leaves and the caged tube lamp of the Mars City hangar.
Doors face +x with y across. The leaves keep the originals' outlines, because the game derives how far they slide from their size."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc
from supplies import soft
from airlock import bolt, halve, bar

def F(q, a, b, mat='paint', tp=0, e=.14, seg=2, ang=30):
    """plate on the front: outline (y, z) from depth a to b, the front smaller by tp"""
    o = loft('p', [[(x, y, z) for y, z in (inset(q, tp) if tp and x == b else q)] for x in (a, b)], mat); return bevel(o, e, seg, ang) if e else o
def flip(q): return [(-y, z) for y, z in q][::-1]
def both(q): return [q, flip(q)]
def shape(half): return half+[(-y, z) for y, z in half[::-1] if abs(y) > 1e-6]   # right half, from top to bottom
def band(q, w, a, b, mat, e=.14, tp=0): o = F(q, a, b, mat, tp, 0); cut(o, F(inset(q, w), a-1, b+1, 'dark', 0, 0)); return bevel(o, e, 2, 30) if e else o
def rodx(p, l, r, mat='steel', n=20, axis=Y): return bevel(cyl('rod', p, axis, r, l, n, mat), min(.12, r*.3), 1, 40)

def leaf(body, lip, bays, pockets=()):
    """one leaf, front half: a thin core that reaches under its neighbours, a cast body with a raised rim, and sunken bays"""
    P = [F(lip, 0, 3.4, 'dark', 0, .1, 1)]; b = F(inset(body, .22), .2, 6.5, 'paint', .15, 0); r = F(inset(body, 1.1), 6.2, 7.7, 'paint', .35, 0)
    cut(b, *[F(q, 3.6, 9, 'dark', -.5, 0) for q in bays], *[F(q, 4.0, 9, 'dark', 0, 0) for q in pockets]); cut(r, *[F(inset(q, -1.5), 5, 9, 'dark', 0, 0) for q in bays], *[F(q, 4.0, 9, 'dark', 0, 0) for q in pockets]); P += [bevel(b, .22, 2, 30), bevel(r, .28, 3, 30)]
    for q in bays: P += [band(inset(q, .1), .9, 3.4, 4.5, 'rubber', .15)]
    return P
def ribbed(q, d0, d1, mat, step=2.2, w=.9, along=0):
    """floor of a bay with raised ribs that follow its outline"""
    P = [F(inset(q, 1), 3.2, d0, mat, 0, .1, 1)]; i = 1 if along == 0 else 0; lo, hi = min(p[i] for p in q)+1.6, max(p[i] for p in q)-1.6; v = lo
    while v+w <= hi:
        cr = []
        for k, a in enumerate(q):
            c = q[(k+1) % len(q)]
            for h in (v, v+w):
                if (a[i]-h)*(c[i]-h) < 0: cr.append((h, a[1-i]+(c[1-i]-a[1-i])*(h-a[i])/(c[i]-a[i])))
        if len(cr) == 4:
            L = [x for h, x in cr if h == v]; H = [x for h, x in cr if h != v]
            if len(L) == 2 and len(H) == 2:
                a, b = max(min(L), min(H))+1.7, min(max(L), max(H))-1.7
                if b-a > 1.5: P.append(F(rect(a, v, b, v+w, .2) if along == 0 else rect(v, a, v+w, b, .2), d0-.1, d1, mat, .15, .1, 1))
        v += step
    return P

TOP = shape([(96, 48), (96, 32), (80, 16), (80, 8), (72, 0), (64, 0), (48, -16), (48, -40), (32, -40), (28, -48), (12, -48), (8, -40)])
def top():
    up = [(66, 47.6), (66, 30), (-66, 30), (-66, 47.6)][::-1]; hub = [(-64, 25), (-32.5, -5.5), (32.5, -5.5), (64, 25)]; P = leaf(TOP, TOP, [up, hub], [rr(-17, -31.5, 17, -20.5, 2)])
    # upper bay: louvres and two rams
    P += ribbed([(-66, 31), (66, 31), (66, 47), (-66, 47)], 3.9, 5.2, 'dark', 1.9, .8)
    for s in (-1, 1):
        P += [rodx((5.6, s*10 if s > 0 else -44, 38.6), 34, 1.7, 'frame', 28), rodx((5.6, s*44 if s > 0 else -60, 38.6), 16, .85, 'steel', 20)]
        P += [rodx((5.6, s*c-1, 38.6), 2, 2.1, 'dark', 28) for c in (11, 43)]+[F(rr(s*60-3, 35, s*60+3, 42.2, 1), 3.4, 7.0, 'steel', .2, .2)]+[bolt((7.0, s*60+u, 38.6), X, .6, .35) for u in (-1.6, 1.6)]
        P.append(F(rr(s*27-2, 34.8, s*27+2, 42.4, .6), 3.4, 6.2, 'steel', .2, .15)); P.append(hose('h', [(4.6, s*12, 40.8), (5.6, s*5, 44), (4.6, s*1.2, 45.8), (4, s*1.2, 47)], .45, 'rubber', 8, 6))
    # middle bay: brushed plates between struts
    P.append(F(inset(hub, 1), 3.2, 4.0, 'dark', 0, .1, 1))
    cen = [(-13.4, -3.4), (13.4, -3.4), (13.4, 22.8), (-13.4, 22.8)]; side = [(18.2, -3.4), (31.6, -3.4), (58.4, 22.8), (18.2, 22.8)]
    for q in [cen]+both(side): P += [F(q, 3.8, 5.3, 'frame', .3, .25, 3)]
    P += [F(rr(-9.5, .5, 9.5, 8.5, 1.2), 5.1, 5.9, 'frame', .25, .2, 3), F(rr(-7.5, 2.2, 7.5, 6.8, .8), 5.7, 6.2, 'accent', .1, .08, 1)]+[bolt((5.3, y, z), X, .55, .3, 'steel', 'socket') for y in (-11.4, 11.4) for z in (-1.4, 20.8)]
    P += [F(bar(0, 15.5, math.radians(a), 13, .9), 5.2, 5.75, 'frame', .15, .1, 1) for a in (0,)]+[F(rect(-6.5, 12.2+k*2.2, 6.5, 13.1+k*2.2, .2), 5.2, 5.8, 'frame', .15, .1, 1) for k in range(4)]
    for s in (-1, 1):
        P.append(F(rect(s*15.8-1.5, -5.2, s*15.8+1.5, 24.6), 3.5, 7.0, 'paint', .35, .25, 3)); P += [bolt((7.0, s*15.8, z), X, .5, .35) for z in (-2.5, 10, 22)]
        P.append(F(bar(s*37.5, 11.2, s*math.radians(-44), 30, 2.4), 5.0, 6.7, 'steel', .3, .25, 3)); P += [bolt((5.3, s*y, z), X, .55, .3, 'steel', 'socket') for y, z in ((20.4, 20.6), (20.4, -1.3), (30.4, -1.3), (53.6, 20.6))]
        # shoulders: hinge blocks, grips and lifting eye
        P.append(F(rr(s*81-5.6, 36, s*81+5.6, 44.5, 1.0), 7.4, 7.95, 'accent', .1, .1, 1)); P.append(F(rr(s*77-4, 27, s*77+4, 33.4, .8), 7.4, 7.9, 'steel', .15, .12, 1))
        P += [bolt((7.65, s*y, z), X, .7, .3) for y, z in ((92, 45), (92, 34.5), (70, 45), (74.5, 12.5), (68.5, 4.5))]
        P.append(F(bar(s*62, 8.5, s*math.radians(45), 19, 2.2), 7.4, 7.95, 'steel', .2, .15, 2))
    # tongue: plate with a pull bar, dowels
    t = F(rr(-43, -36.5, 43, -14, 2.2), 7.3, 7.95, 'frame', .2, .15, 2); cut(t, F(rr(-17, -31.5, 17, -20.5, 2), 5, 9, 'dark', 0, 0)); P.append(t)
    P += [F(rr(-16.8, -31.3, 16.8, -20.7, 1.8), 3.6, 4.2, 'dark', 0, 0)]+[rodx((6.4, -14, -26), 28, .95, 'steel', 20)]+[F(rr(s*12.5-1.2, -28, s*12.5+1.2, -24, .5), 4.6, 6.9, 'steel', .2, .15, 2) for s in (-1, 1)]
    P += [F(rr(s*31-7, -30.5, s*31+7, -20.5, .9), 7.8, 7.98, 'accent', .05, .04, 1) for s in (1,)]+[F(rect(-37.5+k*2.6, -30.5, -36.3+k*2.6, -20.5, .3), 7.8, 7.98, 'dark', .05, .04, 1) for k in range(6)]
    P += [bolt((7.65, y, z), X, .6, .33, 'steel', 'socket') for y in (-40.5, -20, 20, 40.5) for z in (-34, -16.6)]+[F(rr(s*20-4.4, -47.4, s*20+4.4, -41.5, .9), 7.4, 7.95, 'steel', .2, .15, 2) for s in (-1, 1)]
    return join('jumbodoortop', P)

def bottom():
    lip = [(-56, 20), (56, 20), (64, 12), (64, -20), (-64, -20), (-64, 12)]
    body = [(-48, 20), (-32, 20), (-28, 12), (-12, 12), (-8, 20), (8, 20), (12, 12), (28, 12), (32, 20), (48, 20), (48, 12), (64, -4), (64, -20), (-64, -20), (-64, -4), (-48, 12)]
    bay = [(-46.5, -14.5), (46.5, -14.5), (46.5, -8.5), (37.5, 2.6), (-37.5, 2.6), (-46.5, -8.5)]; P = leaf(body, lip, [bay])
    P.append(F(inset(bay, 1), 3.2, 4.0, 'dark', 0, .1, 1)); P.append(F([(-27.5, -13), (27.5, -13), (27.5, 1.2), (-27.5, 1.2)], 3.8, 5.2, 'frame', .3, .25, 3))
    for q in both([(31.5, -13), (44.8, -13), (44.8, -9.2), (36.6, 1.2), (31.5, 1.2)]): P.append(F(q, 3.8, 5.2, 'frame', .3, .25, 3))
    for s in (-1, 1):
        P.append(F(rect(s*29.5-1.3, -14.4, s*29.5+1.3, 2.4), 3.5, 7.0, 'paint', .3, .25, 3)); P += [bolt((7.0, s*29.5, z), X, .5, .35) for z in (-12, 0)]+[bolt((5.2, s*y, z), X, .5, .3, 'steel', 'socket') for y in (3, 25.5) for z in (-11, -.8)]
        P.append(F(rr(s*38-3.8, -10.6, s*38+3.8, -4.8, .7), 5.1, 5.7, 'steel', .2, .15, 2)); P += [F(rect(s*38-2.8, -9.6+k*1.3, s*38+2.8, -9.0+k*1.3), 5.6, 5.8, 'dark', 0, .04, 1) for k in range(4)]
        P += [bolt((7.65, s*y, z), X, .65, .33) for y, z in ((61, -17), (61, -6.5), (50, 8), (50, -17), (24, -17.2), (8, 6.5), (35, 7.5))]; P.append(F(rr(s*20-6, 5, s*20+6, 9, .8), 7.4, 7.95, 'steel', .2, .15, 2))
    P.append(F(rect(-63.4, -19.8, 63.4, -18.2), 5, 7.95, 'rubber', .1, .15, 2))
    return join('jumbodoorbottom', P)

def side():
    """left leaf; the right one is its mirror image"""
    full = [(-40, -64), (24, -64), (24, -48), (40, -32), (40, 0), (24, 16), (24, 24), (16, 32), (8, 32), (-8, 48), (-8, 64), (-40, 64)]; body = [(-40, -64), (24, -64), (24, -48), (40, -32), (40, 0), (24, 16), (16, 16), (8, 24), (8, 32), (-8, 48), (-8, 64), (-40, 64)]
    pipe = [(-38.5, -41), (-26, -41), (-26, 30), (-38.5, 30)]; bay = [(-22.6, -41), (8.5, -41), (22, -27.5), (22, -8), (-16, 30), (-22.6, 30)]; P = leaf(body, full, [pipe, bay], [rr(27.7, -24, 32.7, -7.4, 1.6)])
    # service bay: pipes with clamps
    P.append(F(inset(pipe, 1), 3.2, 3.9, 'dark', 0, .1, 1)); P += [rodx((5.5, y, -39.6), 68.2, r, m, 24, Z) for y, r, m in ((-34.9, 1.3, 'steel'), (-31.6, .95, 'accent'), (-28.9, .7, 'rubber'))]
    P += [F(rr(-37.4, z-1.2, -27.2, z+1.2, .5), 3.6, 7.1, 'frame', .25, .2, 2) for z in (-32, -8, 20)]+[bolt((7.1, y, z), X, .45, .3) for z in (-32, -8, 20) for y in (-33.3, -30)]+[rodx((5.5, -34.9, z), 3.4, 1.75, 'dark', 24, Z) for z in (-22, 6)]
    # main bay
    P.append(F(inset(bay, 1), 3.2, 4.0, 'dark', 0, .1, 1)); lo = [(-21.2, -39.6), (7.9, -39.6), (20.6, -26.9), (20.6, -22), (-21.2, -22)]; hi = [(-21.2, -17), (20.6, -17), (20.6, -8.6), (-3.4, 15.4), (-21.2, 15.4)]; cap = [(-21.2, 19.4), (-7.4, 19.4), (-16.6, 28.6), (-21.2, 28.6)]
    P += [F(q, 3.8, 5.3, 'frame', .3, .25, 3) for q in (lo, hi, cap)]; P += [F(rect(-22.4, z-1.3, w, z+1.3), 3.5, 7.0, 'paint', .3, .25, 3) for z, w in ((-19.5, 21.8), (17.4, -3.6))]+[bolt((7.0, y, z), X, .5, .35) for y, z in ((-19.5, -19.5), (0, -19.5), (19, -19.5), (-19.5, 17.4), (-7, 17.4))]
    P += [F(rect(-18, -13+k*2.6, 4, -11.8+k*2.6, .3), 5.2, 5.9, 'frame', .2, .12, 1) for k in range(5)]+[F(rr(-17, -36, 2, -26, 1), 5.1, 5.8, 'frame', .2, .2, 2), F(rr(-15, -34.2, 0, -27.8, .7), 5.7, 6.1, 'accent', .1, .08, 1)]
    P += [bolt((5.3, y, z), X, .5, .3, 'steel', 'socket') for y, z in ((-19.6, -37.8), (6.6, -37.8), (18.7, -23.8), (-19.6, -23.8), (-19.6, -15.2), (18.8, -15.2), (-19.6, 13.6), (-19.6, 26.6))]
    # leading edge: armoured strip with grip and reflectors
    P += [F(bar(30.2, 6.2, math.radians(-45), 9.5, 2.3), 7.4, 7.95, 'lamp', .15, .1, 1), F(bar(30.2, -38.2, math.radians(45), 9.5, 2.3), 7.4, 7.95, 'lamp', .15, .1, 1), F(rr(36, -8, 38.4, .6, .4), 7.4, 7.95, 'lamp', .1, .1, 1), F(rr(36, -32, 38.4, -23.4, .4), 7.4, 7.95, 'lamp', .1, .1, 1)]
    g = F(rr(26, -26, 34.4, -5.4, 1.4), 7.3, 7.95, 'steel', .2, .15, 2); cut(g, F(rr(27.7, -24, 32.7, -7.4, 1.6), 5, 9, 'dark', 0, 0)); P += [g, F(rr(27.9, -23.8, 32.5, -7.6, 1.4), 3.6, 4.2, 'dark', 0, 0), rodx((6.6, 30.2, -24.5), 17.6, .8, 'steel', 18, Z)]
    # head and foot plates
    P += [F(rr(-36, 36, -14, 44, 1.2), 7.4, 7.95, 'frame', .2, .15, 2), F(rr(-36, 51, -13, 61, 1.2), 7.4, 7.95, 'steel', .2, .15, 2), F(rr(-36, -60.5, 4, -46, 1.6), 7.4, 7.95, 'frame', .2, .15, 2), F(rr(8, -61, 21, -50, 1), 7.4, 7.95, 'steel', .2, .15, 2)]
    P += [F(rect(-33+k*3, 53, -31.6+k*3, 59, .3), 7.85, 7.98, 'dark', .02, .03, 1) for k in range(7)]+[F(rr(-33, -57.5, -18, -49, .8), 7.85, 7.98, 'accent', .05, .04, 1)]
    P += [bolt((7.65, y, z), X, .65, .33) for y, z in ((-38, 62), (-10.4, 62), (-38, 33.6), (-6.5, 38.5), (6, 21.5), (-38, -43.8), (12, -46.6), (22, -45), (-38, -62), (30, 1))]
    P.append(F(rect(-39.8, -63.8, 23.8, -62.6), 5, 7.95, 'rubber', .1, .15, 2))
    return join('jumbodoorside', P)

# ---- frame: a quarter (front, right), mirrored to the other three ----
def cross(q, y0, y1, mat, e=.3, seg=3, ang=24):
    """outline (depth, z) drawn out along y"""
    o = loft('c', [[(x, y, z) for x, z in q] for y in (y0, y1)], mat); return bevel(o, e, seg, ang) if e else o
def follow(pts, w, a, b, mat, e=.12):
    """strip of width w on the inner side of an open line of (y, z)"""
    n = []
    for i in range(len(pts)):
        d = [(Vector(q)-Vector(p)).normalized() for p, q in zip(pts[max(0, i-1):i+1], pts[max(1, i):i+2])]; m = [Vector((-v.y, v.x)) for v in d]; k = sum(m, Vector((0, 0))); n.append(Vector(pts[i])+k*(w/max(k.dot(m[0]), .3)))
    return F([tuple(p) for p in pts]+[tuple(p) for p in n[::-1]], a, b, mat, 0, e)

def frame():
    P = []; q = [(-2, 151.6), (109.8, 151.6), (151.6, 109.8), (151.6, -1), (104.2, -1), (104.2, 8.1), (128.2, 32.1), (128.2, 104.1), (104.1, 128.2), (-2, 128.2)]
    P.append(F(q, 8.3, 16.6, 'frame', 0, .4, 3)); P += [F([(147, -1), (151.9, -1), (151.9, 110), (147, 108.2)], -1, 9, 'frame', 0, 0), F([(108.2, 147), (110, 151.9), (151.9, 110), (147, 108.2)], -1, 9, 'frame', 0, 0), F([(-2, 147), (108.2, 147), (110, 151.9), (-2, 151.9)], -1, 9, 'frame', 0, 0)]
    # rubber seal all round the opening and a steel guard rail over it
    line = [(104.2, 1), (104.2, 8.1), (128.2, 32.1), (128.2, 104.1), (104.1, 128.2), (-2, 128.2)]; P += [follow(line, .9, 9.2, 10.8, 'rubber', .15), follow(line, .55, 13.6, 14.8, 'steel', .1)]
    A = lambda q, a=16.2, b=19, tp=.7, e=.35, mat='paint': F(q, a, b, mat, tp, e, 3)
    # foot: gusset with a trussed window
    foot = [(105.2, .6), (150.6, .6), (150.6, 50.8), (129.4, 50.8), (129.4, 32), (105.2, 7.8)]; win = [(117, 5.2), (144.5, 5.2), (144.5, 24.5), (139.5, 29.5), (134.5, 29.5), (117, 12)]
    f = F(foot, 16.2, 19, 'paint', .7, 0); cut(f, F(win, 14, 22, 'dark', -.4, 0)); P += [bevel(f, .35, 3, 30), band(inset(win, -.2), 1.1, 16.4, 18.4, 'steel', .2), F(inset(win, .6), 16.2, 16.9, 'dark', 0, .1, 1)]
    P += [F(bar(128.5, 14.5, math.radians(45), 17, 2.2), 16.6, 18.3, 'paint', .3, .25, 3), F(bar(139, 16.5, math.radians(-52), 22, 2.2), 16.6, 18.2, 'paint', .3, .25, 3), F(rr(131.6, 6.4, 137.6, 12.4, 1), 16.6, 18.6, 'steel', .3, .2, 2), bolt((18.6, 134.6, 9.4), X, 1.1, .6)]
    P += [bolt((19, y, z), X, .85, .5) for y, z in ((108.2, 3.4), (147.8, 3.2), (147.8, 30), (131.8, 36.2), (131.8, 48.4), (147.8, 48.4))]
    slot = lambda q, d=19: [band(q, .55, d-.3, d+.35, 'steel', .12), F(inset(q, .5), d-.2, d+.08, 'dark', 0, .03, 1)]
    P += slot(rr(137.6, 37.5, 141.4, 47, 1))
    # upper post and shoulder
    P.append(A([(129.4, 85), (150.6, 85), (150.6, 108.2), (129.4, 103.2)])); P += slot(rr(137.6, 88, 141.4, 97.5, 1)); P += [bolt((19, y, z), X, .85, .5) for y, z in ((131.9, 87.6), (147.8, 87.6), (147.8, 103.6), (132, 101.2))]
    P.append(A([(129.0, 105.8), (149.4, 110.6), (110.6, 149.4), (105.8, 129.0)])); g = (1/math.sqrt(2),)*2
    P += [F(bar(129.6, 129.6, math.radians(-45), 17, 5.4), 18.6, 19.8, 'steel', .3, .25, 3)]+[F(bar(129.6+k*2*g[0], 129.6-k*2*g[0], math.radians(45), 3.4, .9), 19.6, 19.95, 'dark', 0, .06, 1) for k in (-2, -1, 0, 1, 2)]+[bolt((19, y, z), X, .85, .5) for y, z in ((131.6, 109), (109, 131.6), (144.4, 112.4), (112.4, 144.4), (118.6, 124), (124, 118.6))]
    # header: panel over the signal light
    h = F([(73.4, 129.2), (103.6, 129.2), (108.6, 150.6), (73.4, 150.6)], 16.2, 19, 'paint', .7, 0); cut(h, F(rr(74.9, 130.6, 93.4, 137.2, .8), 17.2, 22, 'dark', 0, 0)); P.append(bevel(h, .35, 3, 30))
    P += [band(rr(74.4, 130.1, 93.9, 137.7, 1), .9, 18, 20.1, 'steel', .2), F(rect(76, 131.9, 92, 135.6), 17, 19.1, 'lamp', 0, .1, 1), cross([(18.8, 137.1), (22.6, 136.5), (22.8, 137.0), (18.8, 139)], 74.2, 94.1, 'steel', .15, 2)]+slot(rr(78, 143.4, 92, 146.8, .9))+[bolt((19, y, z), X, .85, .5) for y, z in ((75.8, 148), (105.4, 148), (101.6, 131.8), (97.4, 139.8))]
    # header: tube trough between three ribs
    P.append(cross([(8.3, 141.2), (18.4, 141.2), (18.9, 142), (16.4, 151.7), (8.3, 151.7)], 8.6, 55.4, 'paint', .35)); P.append(cross([(8.3, 128.3), (18.6, 128.3), (19, 128.8), (19, 130.4), (17.6, 131), (17.6, 140), (18.6, 140.6), (18.6, 141.6), (8.3, 141.6)], 8, 56, 'frame', .15, 2))
    P += [F(rect(12+k*4.3, 132.4, 14.6+k*4.3, 138.6, .3), 17.4, 18.0, 'steel', .15, .1, 1) for k in range(10)]
    slope = lambda t: (18.9-2.5*t, 142+9.7*t)
    n = Vector((9.7, 0, 2.5)).normalized()
    for y0, y1, z0, z1, m, d in ((14, 30, .3, .62, 'dark', .1), (36, 50, .25, .75, 'steel', .35)):
        a, b = slope(z0), slope(z1); P.append(bevel(loft('s', [[(a[0]+n.x*k, y0, a[1]+n.z*k), (a[0]+n.x*k, y1, a[1]+n.z*k), (b[0]+n.x*k, y1, b[1]+n.z*k), (b[0]+n.x*k, y0, b[1]+n.z*k)] for k in (-.3, d)], m), .08, 2))
    P += [bolt((slope(t)[0], y, slope(t)[1]), n, .8, .45) for y in (11, 33, 53.2) for t in (.2, .85)]
    rib = [(8.3, 128.3), (18.6, 128.3), (26.2, 131.8), (26.6, 132.4), (26.6, 139.6), (26.2, 140.4), (16.2, 151.9), (8.3, 151.9)]
    for y0, y1 in ((-2, 7.6), (56.6, 71.4)):
        P.append(cross(rib, y0, y1, 'paint', .45, 3)); c = (y0+y1)/2 if y0 > 0 else 0; w = 4.6 if y0 > 0 else 4
        P += [F(rr(c-w, 133.2, c+w, 138.9, .7), 26.3, 26.85, 'steel', .1, .08, 1)]+[F(rect(c-w+1+k*1.9, 134.2, c-w+2+k*1.9, 137.9, .2), 26.7, 27.0, 'dark', 0, 0) for k in range(4)]
        t = Vector((11.5, 0, 10.0)).normalized(); o = Vector((26.2, 0, 140.4)); u = Vector((-10.0, 0, 11.5)).normalized()
        for a, b, i, m, d in ((2.2, 12.6, w*.55, 'dark', .12), (1.4, 13.4, w*.8, 'steel', .3)): P.append(bevel(loft('v', [[tuple(o+u*v+t*k+Vector((0, y, 0))) for y, v in ((c-i, a), (c+i, a), (c+i, b), (c-i, b))] for k in (-.4, d if m == 'steel' else .42)], m), .1, 2))
    P += [disc((23.5, y, 135.5), Y, 3.7, .9, 'steel', .15, 32) for y in (7.6, 55.6)]
    # wire guard round the tube
    P += [hose('g', [(17.8, y, 139.4), (22.5, y, 139.9), (26.2, y, 138.2), (27.0-.2, y, 135.5), (26.2, y, 132.8), (22.5, y, 131.1), (18.6, y, 131.4)], .17, 'steel', 8, 5) for y in (16, 24, 32, 40, 48)]+[cyl('w', (d, 8.4, z), Y, .15, 47.4, 8, 'steel') for d, z in ((26.7, 135.5), (24.6, 139.2), (24.6, 131.9))]
    # screen housing on the post
    o = [(125.2, 57), (128, 53.2), (145, 53.2), (154.8, 57), (154.8, 79), (145, 82.8), (128, 82.8), (125.2, 79)]; fr = [(127.6, 56.2), (145.8, 56.2), (145.8, 78.8), (127.6, 78.8)]
    b = loft('box', [[(x, y, z) for y, z in inset(o, i)] for x, i in ((8.4, .6), (9.4, 0), (17.6, 0), (24.6, 2.0))], 'paint'); cut(b, F(rect(129, 58.4, 143, 76.6), 24.0, 30, 'dark', 0, 0)); P.append(bevel(b, .35, 3, 24)); P.append(band(rr(128.3, 57.7, 143.7, 77.3, .9), .85, 24, 25.35, 'steel', .15))
    P += [F(rr(146, 60, 149, 75, .6), 22.4, 23.5, 'dark', .1, .1, 1)]+[F(rect(146.3, 61+k*2.3, 148.7, 62+k*2.3), 23.2, 24, 'steel', .1, .08, 1) for k in range(6)]+[F(rect(129, 58.4, 143, 76.6), 23.8, 24.6, 'dark', 0, 0)]
    P += [hose('c', [(18, 145.4, z0), (20.6, 145.4, z0+s*3.4), (20.6, 145.4, z0+s*9), (18, 145.4, z0+s*13)], .7, 'rubber', 10, 6) for z0, s in ((52.8, -1), (83.2, 1))]+[bevel(cyl('n', (17.6, 145.4, z), X, 1.25, 1.2, 16, 'steel'), .12, 2) for z in (39.8, 96.2)]
    # sill: tread plates with slots, the lower leaf sinks between front and back
    P.append(cross([(8.3, -11.6), (8.3, -.5), (18.2, -.5), (18.5, -1), (18.5, -15.6), (18.1, -16), (-1, -16), (-1, -12), (8, -12)], -2, 139.8, 'frame', .2, 2)); P.append(loft('e', [[(x, y, z) for y, z in ((139.6, -16), (140, -16), (151.9, 0), (147, 0), (139.6, -.5))] for x in (-1, 17.4)], 'frame'))
    P += [F(rect(1+k*35, -14.6, 33.4+k*35, -2.2, 1), 18.3, 19.0, 'paint', .15, .12, 2) for k in range(4)]
    tread = lambda y0, y1: bevel(loft('t', [[(x, y, z) for x, y in rr(9, y0, 18.4, y1, .5)] for z in (-.7, -.12)], 'steel'), .1, 2)
    P += [tread(1+k*17.4, 17.4+k*17.4) for k in range(6)]+[bevel(loft('r', [[(x, y, z) for y, x in bar(3.4+k*3.48, 13.7+(1.9 if k % 2 else -1.9), math.radians(45 if k % 2 else -45), 3.6, .7)] for z in (-.2, 0)], 'steel'), .06, 1) for k in range(29)]
    o = join('jumbodoorfrm', P); halve(o, (0, 1, 0)); halve(o, (1, 0, 0)); return o

def tubes():
    """round tubes behind the wire guards, with the game's own glowing material"""
    out = []; n = 20
    for sd in (1, -1):   # front, back
        for sy in (1, -1):
            for i in range(n):
                a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, y: (sy*sd*y, -sd*(22.9+2.7*math.cos(t)), 135.5+2.7*math.sin(t)); q = [p(a, 8.4), p(a, 55), p(b, 55), p(b, 8.4)]; h = [.515+.255*math.sin(t) for t in (a, b)]; w = [(0, h[0]), (1, h[0]), (1, h[1]), (0, h[1])]
                if sy < 0: q, w = q[::-1], w[::-1]
                out.append(('textures/base_door/doorlamp2', *q, w))
    for s in (1, -1): out += [('textures/base_door/doorlight', *([(a, y, z) for a, z in ((x0, 132), (x1, 132), (x1, 135.5), (x0, 135.5))][::s]), [(1 if abs(a) == 76 else 0, v) for a, v in ((x0, 0), (x1, 0), (x1, 1), (x0, 1))][::s]) for y in (-19.5*s,) for x0, x1 in ((76, 92), (-92, -76))]
    G = [(129.2, 58.6), (142.8, 58.6), (142.8, 76.4), (129.2, 76.4)]; out += [('textures/common/entitygui', *[(a, -25.5, z) for a, z in G]), ('textures/common/entitygui2', *[(-a, 25.5, z) for a, z in G])]
    return out

# ---- collision: convex slabs of the originals' outlines ----
def slabs(polys, d): return [('slab', q, -d, d) for q in polys]
SOLID_TOP = slabs([[(-96, 32), (-80, 16), (80, 16), (96, 32), (96, 48), (-96, 48)], [(-80, 8), (-72, 0), (72, 0), (80, 8), (80, 16), (-80, 16)], [(-64, 0), (-48, -16), (48, -16), (64, 0)], rect(-48, -40, 48, -16)]+[[(s-10, -40), (s-8, -48), (s+8, -48), (s+12, -40)] for s in (20,)]+[[(-32, -40), (-28, -48), (-12, -48), (-8, -40)]], 8)
SOLID_BOTTOM = slabs([[(-64, -20), (64, -20), (64, 12), (56, 20), (-56, 20), (-64, 12)]], 8)
SOLID_SIDE = slabs([rect(-40, -64, 24, -48), [(-40, -48), (24, -48), (40, -32), (40, 0), (24, 16), (-40, 16)], [(-40, 16), (24, 16), (24, 24), (16, 32), (-40, 32)], [(-40, 32), (8, 32), (-8, 48), (-40, 48)], rect(-40, 48, -8, 64)], 8)
SOLID_FRAME = slabs([[(-104, 128), (104, 128), (110, 152), (-110, 152)]], 19)+slabs([rect(-8, 132, 8, 140)]+[rect(s*64-8, 132, s*64+8, 140) for s in (-1, 1)], 27)+[((-140, a, -16), (140, b, 0)) for a, b in ((-19, -8), (8, 19))]+[((-140, -8, -16), (140, 8, -12))]
for q, d in (([(104, 0), (128, 0), (128, 32), (104, 8)], 19), (rect(128, 0, 152, 53), 19), (rect(125, 53, 155, 83), 25), ([(128, 83), (152, 83), (152, 110), (128, 104)], 19), ([(128, 104), (152, 110), (110, 152), (104, 128)], 19)): SOLID_FRAME += slabs([q, [(-x, z) for x, z in q[::-1]]], d)

def closed_doors():
    """The Mars City hangar has a flat picture where the leaves should be. The frame carries the front of the four closed leaves for it, in materials that only the hangar's skin makes visible"""
    import numpy as np
    out = []
    for n, x, z, m in (('top', 0, 80, 1), ('bottom', 0, 20, 1), ('side', -88, 64, 1), ('side', 88, 64, -1)):
        f = np.load('maps/jumbodoor%s_mesh.npz' % n); K, T = f['K'], f['T']; P, N = (np.stack([m*v[:, 1], -v[:, 0], v[:, 2]], 1) for v in (K[:, :3], K[:, 5:])); out.append(('d3r_models/city/hangardoor%s' % n, P+(x, 0, z), N, K[:, 3:5], T[:, ::m]))
    return out

# ---- caged tube lamp under the hangar's platform: hangs from a mesh frame, x along the tube, light goes down ----
def lamp():
    P = []; U = lambda q, x0, x1, m, e=.2, s=2: (lambda o: bevel(o, e, s, 28) if e else o)(loft('u', [[(x, y, z) for y, z in q] for x in (x0, x1)], m))
    rod = lambda a, b, r=.16, m='steel', n=8: cyl('rod', a, Vector(b)-Vector(a), r, (Vector(b)-Vector(a)).length, n, m)
    # housing: cast spine with cooling ribs, end caps, two folded reflector wings
    spine = [(-6.8, -.3), (-9.5, -1.4), (-12.5, -3.4), (-6.6, -6.8), (6.6, -6.8), (12.5, -3.4), (9.5, -1.4), (6.8, -.3)]; P.append(U(spine, -45.6, 45.6, 'paint', .3, 3))
    for s in (-1, 1):
        P.append(U([(y*1.03, z-.08) for y, z in spine[:3]]+[(-5.4, -9.9), (5.4, -9.9)]+[(y*1.03, z-.08) for y, z in spine[5:]], *sorted((s*45.2, s*48.2)), 'frame', .35, 3)); P += [bolt((s*48.2, y, z), (s, 0, 0), .5, .3) for y, z in ((-8, -3.2), (8, -3.2), (0, -1.8))]
        P += [bevel(cyl('gland', (s*48.2, 0, -5.5), (s, 0, 0), 1.3, .9, 20, 'steel'), .15, 2)] if s > 0 else []
        w = [(s*6.0, -6.4), (s*12.8, -4.6), (s*16.6, -6.2), (s*24.2, -.4), (s*24.3, .0), (s*23.9, .0), (s*16.5, -5.5), (s*12.7, -3.9), (s*5.8, -5.8)]; P.append(U(w if s > 0 else w[::-1], -47.6, 47.6, 'frame', .08, 1))
        lip = [(s*23.4, -.35), (s*24.3, -.35), (s*24.3, .55), (s*23.4, .55)]; P.append(U(lip, -47.6, 47.6, 'steel', .15, 2))
        for x in (-40, -24, -8, 8, 24, 40): P.append(U([(s*11, -4.2), (s*16.6, -5.4), (s*23.6, -.1), (s*20, .5), (s*12, -1.6)], x-.35, x+.35, 'frame', .1, 1)); P.append(bolt((x, s*20.6, -3.3), (0, s*.6, -.8), .4, .25))
    P += [U([(-6.2, -.6), (-6.2, .3), (6.2, .3), (6.2, -.6)], x-.3, x+.3, 'paint', .1, 1) for x in range(-42, 43, 4) if abs(abs(x)-24) > 3]
    P.append(U([(-6.0, -6.6), (-5.0, -7.15), (5.0, -7.15), (6.0, -6.6)], -45, 45, 'lamp', .1, 1))   # white reflector
    # tube sockets and wire cage
    for s in (-1, 1): P += [bevel(cyl('sock', (s*45.4, 0, -8.2), (-s, 0, 0), 2.2, 2.6, 28, 'dark'), .2, 2), bevel(cyl('ring', (s*42.8, 0, -8.2), (-s, 0, 0), 1.95, .5, 28, 'steel'), .1, 1)]
    hoop = lambda x: [(x, 8.6, -5.7), (x, 7.6, -8.6), (x, 4.6, -11.0), (x, 0, -11.9), (x, -4.6, -11.0), (x, -7.6, -8.6), (x, -8.6, -5.7)]
    P += [hose('hoop', hoop(x), .2, 'steel', 8, 5) for x in range(-40, 41, 8)]+[rod((-44.6, y, z), (44.6, y, z)) for y, z in ((0, -11.9), (4.6, -11.0), (-4.6, -11.0), (7.7, -8.5), (-7.7, -8.5))]
    P += [disc((x, s*8.6, -5.75), Z, .5, .5, 'steel', .1, 12) for x in range(-40, 41, 8) for s in (-1, 1)]
    # hanger: welded mesh in a tube frame, held to the spine by two shoes and to the platform by two lugs
    P += [bevel(cyl('f', (x, 0, .2), Z, .95, 56.2, 18, 'steel'), .12, 1) for x in (-27.4, 28.4)]+[bevel(cyl('f', (-27.4, 0, z), X, .75, 55.8, 18, 'steel'), .1, 1) for z in (4.2, 55.4)]
    P += [rod((-26.6+k*3.05, .16, 4.4), (-26.6+k*3.05, .16, 55.2), .16) for k in range(1, 18)]+[rod((-27.2, -.16, 4.2+k*3.0), (28.2, -.16, 4.2+k*3.0), .16) for k in range(1, 17)]
    for x in (-27.4, 28.4):
        P.append(loft('shoe', [[(x+u, v, z) for u, v in rr(-2.6*k, -3.2*k, 2.6*k, 3.2*k, .8*k)] for z, k in ((-.6, 1), (.9, 1), (3.4, .5))], 'frame')); P += [bolt((x+u, v, .9), Z, .5, .3) for u in (-1.7, 1.7) for v in (-2.4, 2.4)]
        P.append(bevel(loft('lug', [[(x+u, v, z) for u, v in rr(-2.4, -2.8, 2.4, 2.8, .7)] for z in (55.6, 56.6)], 'frame'), .15, 2)); P += [bevel(cyl('clamp', (x, 0, z), Z, 1.35, 1.6, 20, 'frame'), .15, 2) for z in (18, 38)]
    P.append(hose('cable', [(49.1, 0, -5.5), (51.0, 0, -4.4), (50.4, .6, 1.5), (43, 1.2, 4), (30.4, 1.4, 7), (29.8, 1.2, 14), (29.9, 1.2, 30), (29.8, 1.2, 46), (29.6, .8, 56.4)], .42, 'rubber', 10, 8)); P += [bevel(cyl('tie', (29.2, .6, z), Z, 1.15, .4, 12, 'dark'), .06, 1) for z in (12, 26, 47)]
    P.append(bevel(loft('plate', [[(x, y, z) for x, z in rr(-5.5, 25, 6.5, 31, .6)] for y in (-.45, -.8)], 'accent'), .08, 1))
    return join('hangarlamp', P)
def lamp_tube():
    """the glowing tube, with the game's material and its colour"""
    out = []; n = 20
    for i in range(n):
        a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, x: (x, 1.75*math.sin(t), -8.2-1.75*math.cos(t)); h = [.5+.36*math.sin(t) for t in (a, b)]
        out.append(('textures/base_light/striplight3', p(a, -43), p(a, 43), p(b, 43), p(b, -43), [(.06, h[0]), (.94, h[0]), (.94, h[1]), (.06, h[1])]))
    return out
