# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resurrection of Evil: storage closet with open doors, plaque and picture frame of the trophies, the display tank of Phobos, its security
platform with the scanner arms, a steel support and the silo caps of Erebus"""
import cabin, plant
from viewers import *

A2 = lambda s, a, b: sorted((s*a, s*b))
PIC = ((0, 0), (1, 0), (1, 1), (0, 1))

# --- storage closet ---------------------------------------------------------------------------------------------------------------------------------------
def door(s):
    """one leaf in its own frame: x from the hinge, y 0 inside to 2.2 outside (turned over for s -1), z up"""
    y = lambda q, a, b, m, e=.12, n=2: Fy(q, *A2(s, a, b), m, e, n); L = 41
    P = [y(rr(.1, 14, L, 115.8, .5), .5, 2.2, 'paint', .22, 3)]
    # folded edge all round, two hat profiles inside
    P += [y(rr(.2, 14.1, 2, 115.7, .3), 0, .7, 'paint', .15), y(rr(L-2, 14.1, L-.1, 115.7, .3), 0, .7, 'paint', .15), y(rr(1, 14.1, L-1, 16, .3), 0, .7, 'paint', .15), y(rr(1, 113.8, L-1, 115.7, .3), 0, .7, 'paint', .15)]
    for z in (44, 82): P += [y(rr(3.6, z, L-4.6, z+3.2, .5), -.2, .8, 'paint', .3, 3)]+[bolt((x, -s*.2, z+1.6), (0, -s, 0), .3, .18, 'steel', 'socket') for x in (6, L-7)]
    # louvres outside, high and low
    for z0 in (22, 99): P += [y(rr(11, z0+k*1.9, 30, z0+.8+k*1.9, .35), 2.0, 2.6, 'paint', .22, 3) for k in range(5)]
    # handle plate, lever and lock; rods inside on the leaf that has the bolt
    P += [y(rr(L-5.6, 50, L-1.6, 66.4, .8, 4), 2.1, 2.55, 'steel', .15, 3), y(rr(L-4.4, 53.4, L-2.8, 64.6, .7, 4), 2.4, 4.1, 'steel', .4, 4), disc((L-3.6, s*2.5, 51.8), (0, s, 0), .62, .35, 'steel', .08, 24), y(rr(L-3.68, 51.3, L-3.52, 52.3, .05), 2.8, 2.9, 'dark', 0)]
    if s > 0:
        P += [sweep([(L-3.6, -.55, 17), (L-3.6, -.55, 113)], .38, 'steel', n=14), Fy(rr(L-6, 56, L-1.6, 61, .4), -.9, .6, 'frame', .15)]+[Fy(rr(L-4.8, z, L-2.4, z+1.6, .2), -1.05, .5, 'frame', .12) for z in (24, 104)]
        P += [y(rr(8, 74, 19, 80, .3), 2.1, 2.4, 'steel', .08), y(rr(8.8, 74.8, 18.2, 79.4, .1), 2.3, 2.45, 'lamp', .02)]
    return P
def closet():
    P = [Hz(rr(-44, -15.1, 44, 18.3, .5), 115.6, 118.2, 'paint', .35, 3), Hz(rr(-41.4, -13.2, 41.4, 17.4, .4), .8, 12, 'frame', .3), Hz(rr(-44, -15.1, 44, 18.3, .4), 11.8, 14, 'paint', .3, 3)]
    P += both(lambda s: [Wx(rr(-15.1, 13, 18.3, 116.5, .4), *A2(s, 41.2, 44), 'paint', .3, 3), Wx(rr(-9, 22, 13, 106, 1.6, 5), *A2(s, 43.8, 44.35), 'paint', .25, 3)])
    P += [Fy(rr(-42, 13, 42, 116.5, .3), 15.2, 18.1, 'paint', .2), Fy(rr(-38, 20, 38, 60, 1.6, 5), 17.9, 18.5, 'paint', .25, 3), Fy(rr(-38, 66, 38, 110, 1.6, 5), 17.9, 18.5, 'paint', .25, 3)]
    # slotted rails that carry the shelves
    for x in (-40.4, 40.4):
        for y in (-8, 12): r = Fy(rr(x-.9, 15, x+.9, 114, .1), y-.6, y+.6, 'steel', 0); cut(r, *[Fy(rr(x-.35, z, x+.35, z+1.5, .1), y-2, y+2, 'dark', 0) for z in range(17, 113, 3)]); P += [r]
    for z in (47.9, 84.1):
        P += [Hz(rr(-39.3, -10.5, 39.3, 14.8, .2), z+3, z+3.6, 'paint', .12), Fy(rr(-39.2, z, 39.2, z+3.5, .2), -10.5, -9.8, 'paint', .2, 3), Hz(rr(-39.2, -10.4, 39.2, -8.6, .1), z, z+.5, 'paint', .1)]+both(lambda s: [Wx(rr(-9.6, z+1.6, 14, z+3.2, .3), *A2(s, 38.6, 40.2), 'steel', .1)])
    # shelf labels, one of them gone; feet
    P += [Fy(rr(x, z+.7, x+7, z+2.8, .15), -10.75, -10.4, 'lamp', .05) for x, z in ((-34, 47.9), (12, 47.9), (-20, 84.1))]+[lathe([(.01, 0), (2, 0), (2.2, .4), (2.2, 1.2), (.01, 1.2)], (x, y, .0), Z, 'rubber', .1, 24) for x in (-37, 37) for y in (-9, 13)]
    for s, a, b in ((-1, (-39.7, -15.3), (-20.5, -35.6)), (1, (40.2, -15.3), (10.6, -39.7))):
        u = Vector((*b, 0)).normalized(); t = Vector((-u.y, u.x, 0)); M = Matrix((u, t, Z)).transposed().to_4x4(); M.translation = Vector((*a, 0)); P += moved(door(s), M)
        c = Vector((*a, 0))+t*s*1.2+u*-.2
        for z in (19.7, 100): P += [lathe([(.01, k*3.6+.1), (.95, k*3.6+.1), (.95, k*3.6+3.5), (.01, k*3.6+3.5)], (c.x, c.y, z), Z, 'steel', .12, 24) for k in range(3)]+[Wx(rr(-14.6, z+.6, -9, z+10.2, .4), *A2(s, 39.4, 41.4), 'steel', .1)]
    return join('storagecloset', flat(P))
CLOSET_S = [((-44, -15.1, .8), (44, 18.3, 14)), ((-44, -15.1, 14), (-41.2, 18.3, 118.2)), ((41.2, -15.1, 14), (44, 18.3, 118.2)), ((-41.2, 15.2, 14), (41.2, 18.3, 118.2)), ((-41.2, -15.1, 115.6), (41.2, 15.2, 118.2)),
    ((-39.3, -10.5, 47.9), (39.3, 14.8, 51.5)), ((-39.3, -10.5, 84.1), (39.3, 14.8, 87.7)), ('column', [(-41.6, -14.2), (-62.1, -49.8), (-60.2, -50.9), (-39.7, -15.3)], 14, 115.8), ('column', [(42.3, -14.8), (40.2, -15.3), (50.8, -55), (52.9, -54.5)], 14, 115.8)]

# --- plaque for the double-barrelled shotgun, frame of the sergeant's picture ----------------------------------------------------------------------------
def boards(v, P, pc):
    """grain along the plaque, with a darker outer board"""
    x, y, z = P.T; g = np.zeros_like(x)
    for k, (w, h) in enumerate(((2.1, .5), (5.3, .3), (13, .22))): g += h*np.sin(z*w+np.sin(y*.21*(k+1)+k*2)*1.6+np.sin(y*.07+z*.4)*2.4)
    wood = (pc[:, 0] > pc[:, 2]*1.7); s = np.clip(1+.26*g, .55, 1.4)*np.where(x < -.6, .72, 1); return np.where(wood[:, None], pc*s[:, None], pc)
def plaque():
    f = lambda d, r=.4: rr(-21.3+d, d, 21.3-d, 17.2-d, r, 5); L = lambda *q: loft('b', [[(x, a, b) for a, b in f(d, r)] for x, d, r in q], 'paint')
    P = [bevel(L((-3.2, 0, .3), (-1.9, 0, .3), (-1.35, .3, .3), (-1.2, .75, .3), (-.9, 1.0, .3), (-.8, 1.7, .3)), .1, 3, 30)]
    c = loft('cove', [[(x, a, b) for a, b in f(d, .3)] for x, d in [(-1.6, 1.5), (-.7, 1.55)]+[(-.7+1.3*(1-math.cos(t)), 1.6+1.1*math.sin(t)) for t in np.linspace(.1, 1.5, 8)]+[(.8, 2.9)]], 'frame'); P += [c]
    P += [bevel(L((-.4, 2.9, .3), (.95, 2.9, .3), (1.2, 3.15, .3)), .06, 3, 30)]
    for y, z in ((-15, 9.9), (8, 6.6)):   # rose with two screws, hook with a leather sleeve so it won't scratch the barrels
        P += [lathe([(.01, 0), (1.75, 0), (1.75, .12), (1.5, .3), (.7, .36), (.6, .6), (.01, .6)], (1.15, y, z), X, 'steel', .03, 48)]+[bolt((1.38, y+k*1.12, z), X, .24, .12, 'steel', 'socket') for k in (-1, 1)]
        P += [sweep(smooth([(1.4, y, z), (2.2, y, z-.1), (2.75, y, z+.1), (3, y, z+.7), (2.98, y, z+1.3)], 6), .27, 'steel', n=18), sweep(smooth([(2.3, y, z-.09), (2.75, y, z+.1), (2.97, y, z+.6)], 6), .34, 'rubber', n=18)]
    q = [(-16.2, 4.1), (-15.6, 3.9), (-15.2, 3.5), (-9.6, 3.5), (-9.2, 3.9), (-8.6, 4.1), (-8.9, 4.7), (-8.6, 5.3), (-9.2, 5.5), (-9.6, 5.9), (-15.2, 5.9), (-15.6, 5.5), (-16.2, 5.3), (-15.9, 4.7)]
    P += [Wx(q, 1.1, 1.38, 'accent', .06, 2)]+[bolt((1.36, y, 4.7), X, .17, .08, 'steel', 'socket') for y in (-15.4, -9.4)]+[Wx(rr(-1, 1.6, 1, 3.2, .3), -3.35, -3, 'steel', .05)]
    return join('db_plaque', flat(P))
PLAQUE_S = [((-3.2, -21.3, 0), (1.2, 21.3, 17.2))]
def picture():
    ring = lambda q, m: loft('f', [[(x, y, z) for x, z in rr(-11.9+d, -9.8+d, 11.9-d, 9.8-d, .12, 2)] for y, d in q], m)
    fr = ring([(0, .1), (-1.0, 0), (-1.35, .12), (-1.5, .35), (-1.5, .55), (-1.3, .75), (-1.28, .95), (-1.05, 1.1), (-1.0, 1.25)], 'paint'); cut(fr, Fy(rr(-10.55, -8.4, 10.55, 8.4, .05), -3, -.45, 'dark', 0)); P = [bevel(fr, .03, 2, 40)]
    P += [Fy(rr(-11, -8.9, 11, 8.9, .1), -.42, -.05, 'frame', .05), sweep(smooth([(-6, -.02, 6.4), (0, .05, 8.6), (6, -.02, 6.4)], 6), .07, 'steel', n=8)]
    return join('sargepic', flat(P))
def picture_art():
    yield ('models/mapobjects/d3xpfiller/sargepic/sargecrop', (-10.55, -.6, -8.4), (10.55, -.6, -8.4), (10.55, -.6, 8.4), (-10.55, -.6, 8.4), PIC)
    yield ('textures/glass/glass2_nvp', (-10.7, -.95, -8.55), (10.7, -.95, -8.55), (10.7, -.95, 8.55), (-10.7, -.95, 8.55), PIC)
PICTURE_S = [((-12.4, -1.9, -10.2), (12.3, .3, 10.2))]

# --- display tank of Phobos -------------------------------------------------------------------------------------------------------------------------------
oval = lambda a, b, r=None: rr(-a, -b, a, b, r or b*.88, 14)
def tank_case():
    at = lambda q, z: [(x, y, z) for x, y in q]; T = lambda q, m, e=.4: bevel(loft('t', [at(oval(a, b), z) for z, a, b in q], m), e, 3, 32); P = []
    P += [T([(.1, 80.5, 29.1), (3.2, 80.5, 29.1), (4.4, 79.4, 28.1)], 'frame'), T([(4, 70.4, 25.4), (11, 70.4, 25.4)], 'dark')]
    body = loft('t', [at(oval(a, b), z) for z, a, b in ((10.4, 75.4, 27), (11.1, 76.3, 27.6), (21, 73.8, 26.8), (31.3, 70.9, 25.7), (38.4, 67, 25), (41, 66, 24.8), (45.5, 68.6, 25.6), (51, 76, 28.4))], 'paint'); P += [bevel(body, .3, 3, 32)]
    rim = loft('t', [at(oval(a, b), z) for z, a, b in ((49.4, 75.4, 28), (50.6, 78.6, 29.8), (52.2, 83.4, 31.8), (53.4, 84.3, 32.5), (58.4, 84.3, 32.5), (59.9, 82.8, 31.2))], 'frame'); cut(rim, loft('c', [at(oval(77.4, 26), z) for z in (54, 70)], 'dark'), loft('c', [at(oval(81, 29.6), z) for z in (57.6, 70)], 'dark')); P += [bevel(rim, .3, 3, 32), T([(50.2, 74, 25.4), (54.4, 74, 25.4)], 'dark', .2)]
    for s in (-1, 1):
        w = lambda q, a, b, m, e=.4, n=3: Fy(q, *A2(s, a, b), m, e, n)
        # keel plate with a round boss in the middle
        boss = ccw([(9.6*math.cos(t), 20.6+9.6*math.sin(t)) for t in np.linspace(math.radians(128), math.radians(412), 40)]+[(3.9, 40.6), (2.4, 42.5), (-2.4, 42.5), (-3.9, 40.6)]); P += [w(boss, 22, 27.9, 'paint', .9, 4), lathe([(.01, 0), (6.8, 0), (6.8, .9), (6.2, 1.3), (5.2, 1.3), (5, .7), (3, .7), (2.8, 1.5), (1.6, 1.9), (.01, 1.9)], (0, s*27.6, 20.6), (0, s, 0), 'frame', .12, 64), w(rr(-1.5, 31, 1.5, 39.6, 1.2, 4), 27.4, 28.3, 'dark', .2)]
        for k in (-1, 1):
            P += [w([(k*x, z) for x, z in ((8.2, 26), (12.6, 26), (31, 37), (31, 48.6), (8.2, 48.6))][::k], 22.6, 27.8, 'paint', .8, 4)]
            P += [w([(k*(20.6+j*2.6+d), 34.4+z+j*1.4) for d, z in ((0, 0), (1, 0), (2.6, 4.4), (1.6, 4.4))][::k], 27.6, 27.95, 'dark', .08) for j in range(3)]+[bolt((k*x, s*27.8, z), (0, s, 0), .5, .32, 'steel', 'hex') for x, z in ((10, 46.8), (29, 46.8), (29.2, 38.6), (10, 28))]
            f = w([(k*x, z) for x, z in ((17.4, 12), (42.4, 12), (38.6, 21.6), (22, 21.6))][::k], 24, 27.7, 'frame', 0); cut(f, *[cyl('c', (k*(24.6+j*3.6+(i % 2)*1.8), s*27, 14.4+i*2.6), (0, s, 0), 1.0, 4, 20, 'dark') for i in range(3) for j in range(4)]); P += [bevel(f, .3, 3, 30)]
            P += [w([(k*x, z) for x, z in ((45.6, 12.4), (60, 12.4), (60, 17.6), (53.6, 35.8), (45.6, 35.8))][::k], 20, 27.4, 'paint', .9, 4)]+[bolt((k*47.4, s*27.4, z), (0, s, 0), .5, .32, 'steel', 'hex') for z in (15, 33)]
            # cooling lines, three in a bundle and one to the boss
            for j in range(3): P += [sweep(bent([(k*(33.4+j*2.4), s*25.2, 48), (k*(33.4+j*2.4), s*26.6, 32.6-j*2.5), (k*45.4, s*26.6, 32.6-j*2.5)], 2, 5), .72, 'steel', n=14)]
            P += [sweep(bent([(k*9, s*26.4, 14.6), (k*14.2, s*26.4, 14.6), (k*14.2, s*26.4, 25)], 2, 5), 1, 'rubber', n=16)]+[lathe([(.8, 0), (1.5, 0), (1.5, 1.4), (.8, 1.4)], (k*14.2, s*26.4, 20), Z, 'steel', .1, 20)]
        for x in (-40, 0, 40):   # clamps that press the glass into its seal
            P += [w(rr(x-3.4, 50.4, x+3.4, 60.6, 1, 4), 29, 34, 'steel', .7, 4), w([(x-2.4, 43), (x+2.4, 43), (x+3.2, 51), (x-3.2, 51)], 24, 32, 'frame', .6, 3), bolt((x, s*33.9, 55.4), (0, s, 0), 1.3, .8, 'steel', 'hex')]
        P += [Wx(rr(-3.2, 50.4, 3.2, 60.6, 1, 4), *A2(s, 80.6, 85.8), 'steel', .7, 4), Wx(rr(-2.4, 42, 2.4, 51, .6), *A2(s, 65, 79), 'frame', .6, 3), bolt((s*85.7, 0, 55.4), (s, 0, 0), 1.3, .8, 'steel', 'hex')]
        # service hatch at one end, plug at the other
        P += [Wx(rr(-9.4, 16, 9.4, 32, 1.6, 5), *A2(s, 66, 74.8), 'frame', .8, 4)]+([Wx(rr(-7.4, 18, 7.4, 30, 1, 4), 74.4, 75.4, 'paint', .3), Wx(rr(-2.6, 19.4, 2.6, 21.2, .5), 75.2, 76.6, 'steel', .3)] if s > 0 else [lathe([(.01, 0), (4.6, 0), (4.6, 1.6), (3.4, 2.2), (.01, 2.2)], (-74.6, 0, 24), (-1, 0, 0), 'rubber', .2, 40)])+[bolt((s*74.8, y, z), (s, 0, 0), .5, .35, 'steel', 'hex') for y in (-8.2, 8.2) for z in (17.4, 30.6)]
    P += [bevel(loft('seal', [at(oval(a, b), z) for z, a, b in ((55, 81.2, 29.8), (58.4, 81.2, 29.8))], 'rubber'), .1, 1, 32)]; cut(P[-1], loft('c', [at(oval(79, 27.6), z) for z in (50, 70)], 'rubber'))
    return join('fishtank', flat(P))
def tank_glass():
    G = 'textures/phobos/case1_glass'; R = [[(x, y, z) for x, y in oval(a, b)] for z, a, b in ((56.4, 80.1, 28.7), (90.5, 79.6, 28.8), (93.6, 78.4, 28.3), (95.8, 76, 27.4), (97.6, 71.6, 25.8), (98.7, 64.5, 23.3))]; n = len(R[0])
    for a, b in zip(R, R[1:]):
        for i in range(n): j = (i+1) % n; uv = lambda p, k: (k/n*4, p[2]/43); yield (G, a[i], a[j], b[j], b[i], (uv(a[i], i), uv(a[j], i+1), uv(b[j], i+1), uv(b[i], i)))
    t = R[-1]; m = n//2   # flat top as a ladder of quads
    for i in range(m-1): a, b, c, d = t[i], t[i+1], t[n-2-i], t[n-1-i]; yield (G, a, b, c, d, tuple((p[0]/43, p[1]/43) for p in (a, b, c, d)))
TANK_S = [('column', [(80, 0), (73, 19), (60, 29), (-60, 29), (-73, 19), (-80, 0), (-73, -19), (-60, -29), (60, -29), (73, -19)], 0, 50), ('column', [(84.3, 0), (77, 21), (63, 32.4), (-63, 32.4), (-77, 21), (-84.3, 0), (-77, -21), (-63, -32.4), (63, -32.4), (77, -21)], 50, 60), ('column', [(80, 0), (73, 19), (60, 28.8), (-60, 28.8), (-73, 19), (-80, 0), (-73, -19), (-60, -28.8), (60, -28.8), (73, -19)], 60, 98.7)]

# --- steel support and silo caps of Erebus ---------------------------------------------------------------------------------------------------------------
OUTL = [(0, 0), (0, -482.6), (101.9, -482.6), (253, -209.6), (253, -29.2), (214, 0)]
def support():
    q = ccw(OUTL); i = lambda d: inset(q, d); y0, y1 = -48.8, 19.5; P = [Fy(q, -29.3, 0, 'frame', 1.6, 3), Fy(i(11), y0+2.4, y1-2.4, 'paint', 1, 3)]
    for s, y in ((-1, y0), (1, y1)):
        w = lambda p, a, b, m, e=1, n=3: Fy(p, *A2(s, abs(y)*0+s*y-a, s*y-b), m, e, n); r = w(i(5), 5, 0, 'paint', 0); cut(r, w(i(24), 40, -4, 'dark', 0)); P += [bevel(r, 1.2, 3, 30)]
        # field plates with gaps between them, ribs over the joints
        for a, b in (((20, -30), (120, -190)), ((128, -30), (236, -190)), ((20, -200), (120, -330)), ((20, -340), (96, -462))): P += [w(rr(a[0], b[1], b[0], a[1], 4, 4), 5, 1.4, 'paint', .8)]
        P += [w([(128, -200), (236, -200), (232, -212), (160, -340), (128, -340)][::-1], 5, 1.4, 'paint', .8), w(rr(12, -200, 243, -190, 1), 5, -1.6, 'frame', .8), w(rr(119, -345, 129, -25, 1), 5, -1.2, 'frame', .8), w(rr(12, -340, 172, -331, 1), 5, -1.4, 'frame', .8)]
        for (x0, z0), (x1, z1) in zip(q, q[1:]+q[:1]):   # bolts along the edge flange
            d = Vector((x1-x0, z1-z0)); L = d.length
            if L < 60: continue
            d /= L; o = Vector((-d.y, d.x)); k = max(2, int(L//34))
            P += [bolt((x0+d.x*(26+(L-52)*j/k)+o.x*13.5, y, z0+d.y*(26+(L-52)*j/k)+o.y*13.5), (0, s, 0), 3, 2, 'steel', 'hex') for j in range(k+1)]
    # slanted foot: a wear plate on the free edge, cable run along the back edge
    d = Vector((151.1, 0, 273)).normalized(); o = Vector((d.z, 0, -d.x)); M = Matrix((d, Vector((0, 1, 0)), -o)).transposed().to_4x4(); M.translation = Vector((101.9, 0, -482.6))
    P += moved([Hz(rr(14, -40, 298, 10.6, 3, 4), -2, 8, 'paint', 1, 3)]+[Hz(rr(x, -44, x+9, 14.6, 1), -4, 6, 'frame', .8) for x in (60, 152, 244)], M @ T(0, 0, -4))
    P += [sweep([(228+k*9, 21.4, -36), (228+k*9, 21.4, -186)], 2.6, 'rubber', n=16) for k in (0, 1)]+[Fy(rr(222, z, 243, z+7, 1), 18.4, 25, 'steel', .6) for z in (-60, -120, -178)]
    return join('erebus_support', flat(P))
SUPPORT_S = [('slab', ccw(OUTL), -29.3, 0), ('slab', inset(ccw(OUTL), 5), -48.8, 19.5)]
def silocap():
    P = []
    for (cy, z0, r, zt, rt) in ((0, 0, 128, 64, 16), (256, 128, 96, 160, 32)):
        c = (-128, cy, z0); h = zt; H = (zt-z0); n = 128; f = lambda t: (r+(rt-r)*t/(math.pi/2), H*(t/(math.pi/2)+.09*math.sin(2*t)))   # the original's cone, a little domed
        pr = [f(t) for t in np.linspace(.05, math.pi/2, 24)]; P += [lathe([(rt-6, H-14), (r-9, 0)]+[(r, 0), (r, 3)]+pr+[(rt-6, H)], c, Z, 'paint', .3, n)]
        P += [lathe([(r-10, -.2), (r+.6, -.2), (r+.6, 5), (r-4, 7), (r-10, 7)], c, Z, 'frame', .6, n), lathe([(rt-5, H-3), (rt+5, H-3), (rt+5, H+1), (rt+3, H+2.6), (rt-5, H+2.6)], c, Z, 'frame', .5, 72)]
        k = 8 if r > 100 else 7
        for i in range(k):   # ribs with bolted feet that follow the dome
            a = 2*math.pi*i/k; e = Vector((math.cos(a), math.sin(a), 0)); u = [f(t) for t in np.linspace(.12, 1.45, 14)]; o = Vector(c)
            q = [(x, z-3) for x, z in u]+[(x+.6, z+2.6) for x, z in reversed(u)]; rib = Fy(ccw(q), -2, 2, 'frame', .5, 2); P += moved([rib, bolt((u[1][0]+1.4, 0, u[1][1]+2.2), (.6, 0, .8), 1.9, 1.2, 'steel', 'hex')], Matrix.Translation(o) @ R(math.degrees(a), 'Z'))
        P += [lathe([(x-1, z-1), (x+1, z+1), (x-1.4, z+1.9), (x-3, z+.4)], c, Z, 'paint', .15, n) for x, z in (f(.7),)]+[bolt((c[0]+(r-4.6)*math.cos(a), cy+(r-4.6)*math.sin(a), z0+6.4), Z, 1.5, 1, 'steel', 'hex') for a in np.linspace(.13, .13+2*math.pi, k*2, endpoint=False)]
        # hatch off the middle and a vent pipe, so that the caps don't look turned on a lathe
        x, z = f(.62); s = math.atan2(f(.6)[1]-f(.66)[1], f(.6)[0]-f(.66)[0]); M = Matrix.Translation(Vector(c)) @ R(200 if r > 100 else 75, 'Z') @ Matrix.Translation((x, 0, z)) @ Matrix.Rotation(math.atan2(f(.56)[0]-f(.68)[0], f(.68)[1]-f(.56)[1])-math.pi/2, 4, 'Y')
        P += moved([lathe([(.01, -3), (11, -3), (11, 2), (9.6, 2.6), (.01, 3.4)], (0, 0, 0), Z, 'paint', .4, 56), Hz(rr(-13.6, -3, -9, 3, .6), -2, 3, 'steel', .4), sweep(bent([(8, -4, 2), (8, -4, 5.4), (8, 4, 5.4), (8, 4, 2)], 1.4, 4), .7, 'steel', n=12)], M)
    return join('erebus_silocap', flat(P))
SILOCAP_S = [('column', [(-128+r*math.cos(a), y+r*math.sin(a)) for a in np.linspace(0, 2*math.pi, 16, endpoint=False)], z0, z1) for y, st in ((0, ((128, 0, 14), (108, 14, 38), (78, 38, 54), (46, 54, 64))), (256, ((96, 128, 138), (80, 138, 150), (58, 150, 160)))) for r, z0, z1 in st]

# --- security platform of Phobos -------------------------------------------------------------------------------------------------------------------------
def arms():
    """the scanner's body in two halves with a groove between them; a gear cabinet hangs on either side"""
    q = ccw([(-85, -80), (-80.6, -88.5), (-73, -93.4), (-64.5, -95.1), (11.9, -95.1), (20.6, -93.4), (28, -88.5), (32.4, -80), (32.4, -65), (28, -56.3), (20.6, -51.4), (11.9, -49.6), (3, -49.6), (-6.1, -36.2), (-24, -36.2), (-38.5, -49.6), (-64.5, -49.6), (-73, -51.4), (-80.6, -56.3), (-85, -65)])
    P = [Fy(inset(q, 5), -5, 5, 'dark', .6)]; c = lambda x: (x, 0, -72.4)
    def half(s):
        o = [bevel(loft('h', [[(x, s*y, z) for x, z in inset(q, d)] for y, d in ((3.2, 1.6), (4.4, 0), (14.4, 0), (15.7, 1.6))], 'paint'), .4, 3, 35)]
        # housing plates on the cheek, big bearing with bolts, bridge in the hump
        o += [Fy(inset(q, 9), *A2(s, 15, 16.2), 'paint', .4), lathe([(.01, 0), (15, 0), (15, 1), (13.6, 1.8), (9, 1.8), (8.6, 1), (5, 1), (4.6, 2.4), (.01, 2.8)], (-62, s*15.9, -72.4), (0, s, 0), 'frame', .2, 72)]+[bolt((-62+11.3*math.cos(a), s*17.6, -72.4+11.3*math.sin(a)), (0, s, 0), .9, .6, 'steel', 'hex') for a in np.linspace(.2, .2+2*math.pi, 8, endpoint=False)]
        o += [Fy(rr(-40, -84, -12, -62, 2, 4), *A2(s, 15.8, 17), 'frame', .35)]+[Fy(rr(-37+k*4.2, -81, -34.8+k*4.2, -65, .9), *A2(s, 16.8, 17.3), 'dark', .12) for k in range(6)]+[Fy(rr(-20, -47, -10, -40, 1.4, 4), *A2(s, 15.4, 16.6), 'accent', .3)]
        # bands round the drum ends
        o += [bevel(Wx(rr(A2(s, 4.2, 16.4)[0], -96, A2(s, 4.2, 16.4)[1], -92.6, .8), x, x+3, 'frame', 0), .3, 2) for x in (-46, 1)]
        return o
    P += [repaint(o, paint='frame', frame='paint') for o in flat([half(s) for s in (-1, 1)])]   # light body, dark cabinets
    for s, x in ((-1, -84), (1, 31.4)):   # snouts with the slot of the scanner
        b = Wx(rr(-13.4, -81.1, 13.4, -63.7, 1, 3), *sorted((x, x+s*13.8)), 'lamp', 0); cut(b, Wx(rr(-3.9, -79, 3.9, -65.8, .6), *sorted((x+s*4, x+s*30)), 'dark', 0)); P += [bevel(b, .5, 3, 30), Wx(rr(-3, -78, 3, -66.8, .4), *sorted((x+s*3, x+s*5)), 'screen', .1), Wx(rr(-14, -81.7, 14, -63.1, 1), *sorted((x+s*2, x+s*4)), 'frame', .4)]+[bolt((x+s*13.7, y, z), (s, 0, 0), .7, .4, 'steel', 'socket') for y in (-10, 10) for z in (-78.4, -66.4)]
    for s in (-1, 1): M = Matrix(((0, .644, 0, 11.6), (-.5, 0, 0, s*26.8), (0, 0, .5, -104), (0, 0, 0, 1))); P += moved([plant.gear_cabinet()], M)
    P += [Wx(rr(-19, -84, 19, -60, 2, 4), 4, 12, 'frame', .6, 3), sweep(smooth([(-8, 12, -40), (-2, 17, -41), (4, 20, -46), (8, 22, -52)], 6), 1.5, 'rubber', n=16), sweep(smooth([(-12, -12, -40), (-4, -18, -42), (4, -21, -48), (8, -22, -54)], 6), 1.5, 'rubber', n=16)]
    return join('security_arms', flat(P))
ARMS_SEC = [('slab', ccw([(-97.8, -81), (-85, -81), (-64.5, -95), (11.9, -95), (32.4, -81), (45.2, -81), (45.2, -63.8), (32.4, -63.8), (12, -49.6), (-64.5, -49.6), (-85, -63.8), (-97.8, -63.8)]), -15.7, 15.7), ('slab', ccw([(-38.5, -49.6), (3, -49.6), (-6.1, -36.2), (-24, -36.2)]), -15.7, 15.7)]+[((-6.4, *sorted((s*16.4, s*37.2))[:1], -104), (25.8, sorted((s*16.4, s*37.2))[1], -40)) for s in (-1, 1)]
def platform():
    P = [Hz(rr(-64, -60, 62, 60, 3, 4), -1.7, 1.4, 'frame', .5), Hz(rr(-62.6, -58.6, 60.6, 58.6, 3, 4), 1, 12.6, 'dark', .4)]
    # walking deck: chequer plates with yellow edge, a hatch in the middle
    P += [Hz(rr(-66, -61.8, 63, 61.8, 3, 4), 12, 13.6, 'accent', .4, 3)]
    for i in range(3):
        for j in range(3):
            x, y = -56+i*37.4, -54+j*36.2; P += [Hz(rr(x, y, x+36.6, y+35.4, 1, 3), 13.2, 14.6, 'frame', .3)]
            if (i, j) != (1, 1): P += [Hz([(x+4+a*4.6+u, y+3.4+b*4.2+v) for u, v in (((-1.5, -.45), (1.5, -.45), (1.5, .45), (-1.5, .45)) if (a+b) % 2 else ((-.45, -1.5), (.45, -1.5), (.45, 1.5), (-.45, 1.5)))], 14.4, 14.85, 'frame', .15, 1) for a in range(7) for b in range(8)]
    P += [Hz(rr(-12, -11.4, 9.6, 10.4, 1.4, 4), 14.4, 15, 'paint', .3), Hz(rr(-5, -8.4, 3, -6, .9), 14.8, 15.5, 'steel', .2)]+[bolt((x, y, 15), Z, .7, .4, 'steel', 'socket') for x in (-10.4, 8) for y in (-9.8, 8.8)]
    # bumpers in the corners: one round block each, foot plate, lamp eye
    for sx in (-1, 1):
        for sy in (-1, 1):
            a = 53.4 if sx > 0 else 56.6; o = [(0, 0)]; q = lambda d: ccw([(sx*x, sy*y) for x, y in [(37, 63.4-d), (54, 63.4-d)]+[(a+(18.4-d)*math.cos(t)-.0, 45+(18.4-d)*math.sin(t)) for t in np.linspace(math.pi/2-.1, 0, 14)]+[(a+18.4-d, 30), (a+3, 30), (a+3, 46), (54, 49), (37, 49)]])
            b = loft('b', [[(x, y, z) for x, y in q(d)] for z, d in ((2.2, 3), (4.6, .6), (7, 0), (16, 0), (19.6, 1.2), (21.8, 3.6), (22.6, 6.4))], 'paint'); P += [bevel(b, .5, 3, 32)]
            v = Vector((sx*.7071, sy*.7071, 0)); p = Vector((sx*a, sy*45, 11))+v*17.6; P += [lathe([(.01, 0), (4.4, 0), (4.4, 1.2), (3.4, 1.8), (3.2, 1), (.01, 1)], p, v, 'rubber', .2, 40)]
            P += [Fy([(sx*x, z) for x, z in ((39, 5), (44, 5), (44, 18), (39, 18))][::sx], *A2(sy, 62.6, 64), 'frame', .3)]+[bolt((sx*41.5, sy*63.9, z), (0, sy, 0), .9, .6, 'steel', 'hex') for z in (7, 16)]
    # side beams with a lamp between two rubber fenders
    for s in (-1, 1):
        P += [Fy(rr(-57, 2.4, 53, 11.6, .8), *A2(s, 57, 61.6), 'frame', .4), Fy(rr(-13.8, 2.6, 10.6, 10.4, .8), *A2(s, 60.6, 61.9), 'lamp', .3), Fy(rr(-57, 1.4, 53, 2.8, .4), *A2(s, 60, 62.8), 'steel', .2)]
        P += [Fy(rr(x0, 1.9, x1, 10.8, 1.4, 4), *A2(s, 59.4, 64.3), 'rubber', .9, 4) for x0, x1 in ((-55.7, -14.8), (11.7, 36.8))]
        P += [Fy(rr(-15, z, 11.8, z+1, .3), *A2(s, 61, 62.9), 'steel', .2) for z in (2.2, 10.2)]
        # carriage below: housing with a rounded back, wheel boxes, brake lines
        c = ccw([(-14.3, -8), (-11, -3), (-6, -1.6), (28, -1.6), (33.7, -6), (33.7, -33), (29, -40), (24, -41.4), (-4, -41.4), (-10, -38), (-14.3, -31)]); P += [bevel(loft('c', [[(x, s*y, z) for x, z in inset(c, d)] for y, d in ((12.6, 2.4), (14.6, 0), (26.4, 0), (28.2, 2.4))], 'frame'), .5, 3, 32), Fy(rr(-8, -34, 27, -12, 3, 5), *A2(s, 27.6, 29), 'paint', .5, 3)]
        P += [lathe([(.01, 0), (5.6, 0), (5.6, 1.4), (4.4, 2), (.01, 2)], (x, s*28.8, -23), (0, s, 0), 'steel', .3, 48) for x in (0, 19)]+[sweep(bent([(30, s*24, -3), (36, s*24, -8), (36, s*24, -26), (31, s*24, -31)], 3, 5), 1, 'rubber', n=14)]
        P += [bolt((x, s*28.9, z), (0, s, 0), .9, .6, 'steel', 'hex') for x in (-5.4, 24.4) for z in (-31.6, -14.4)]
    # bar with the lamp at the front, end rail at the back
    P += [Wx(rr(-29.4, 5.7, 29.4, 22.7, 2.4, 5), 60, 73.4, 'frame', 1.2, 4), Wx(rr(-27, 8.2, 27, 17.6, 1.2, 4), 73, 74.4, 'steel', .4), Wx(rr(-25.6, 9.3, 25.6, 16.3, .8), 74, 74.9, 'lamp', .3), Wx(rr(-29, 2.6, 29, 11.6, 1), -72.6, -62, 'frame', .8, 3)]+[Wx(rr(y, 4.4, y+7, 9.8, .8), -73.4, -72.2, 'dark', .3) for y in (-25, -14, -3.5, 7, 18)]
    P += [Wx(rr(-14, 73.2, 14, 75.4, .3), 52.4, 54.4, 'frame', .2)]
    M = Matrix(((0, .96, 0, 48.1-3.9*.96), (-1.077, 0, 0, 0), (0, 0, .945, 55.5-40.2*.945), (0, 0, 0, 1))); P += moved([repaint(cabin.stand(), paint='frame')], M)
    return join('security_plat', flat(P))
def platform_gui(): yield ('textures/common/entitygui', (48.1, 11.95, 55.5), (48.1, -11.95, 55.5), (52.8, -11.95, 72.7), (52.8, 11.95, 72.7), PIC)
PLAT_S = [((-66, -62, -1.7), (63, 62, 14.6)), ((-14.3, 12.6, -41.4), (33.7, 28.2, -1.7)), ((-14.3, -28.2, -41.4), (33.7, -12.6, -1.7)), ((62, -29.4, 5.7), (74.8, 29.4, 22.7)), ((50, -9, 14.6), (58, 9, 50)), ('slab', [(48, 50), (56, 50), (62, 74), (54, 74)], -15, 15)]+[((*sorted((sx*37, sx*(72 if sx > 0 else 75)))[:1], sorted((sy*30, sy*63.4))[0], 2.2), (sorted((sx*37, sx*(72 if sx > 0 else 75)))[1], sorted((sy*30, sy*63.4))[1], 22.6)) for sx in (-1, 1) for sy in (-1, 1)]
