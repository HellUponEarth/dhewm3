# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The lift cabin that carries the player between levels, and the corner computer desk."""
from kit import *
from office import rr, X, Y, Z
from washroom import disc, screws, tube
from airlock import bolt
from station import F, H, W, round_, ring
from delta import both, halfx

OUT_, IN = (0, -1, 0), (-1, 0, 0)

# ---- lift cabin, x > 0 half. The door is at y = 0, the floor at z = 0, the cage reaches down to -16 and up to 166 ----
XW = 53.0   # inner face of the side walls
def cabin(glass=False):
    P = []; w = lambda q, d0, d1, m, e=.12, s=2, tp=0: W(q, XW+d0, XW-d1, m, e, s, tp)   # on the side wall: d0 behind its face, d1 in front of it
    C = lambda q, d: W(q, XW+d, XW-30, 'dark', 0)
    # ---- floor: pan, chequer plates with drains, kerb
    base = [(-3, 0), (63.4, 0), (63.4, 4), (67.4, 111), (65.7, 123.5), (58.7, 132), (47.6, 135.9), (-3, 135.9)]
    P += [H(base, -15.9, -1.2, 'frame', .4, 3), H([(-3, .1), (63.3, .1), (63.3, 4), (53.6, 4.4), (53.6, 124.4), (-3, 124.4)], -2, -.7, 'dark', 0)]
    for k, (y0, y1) in enumerate(((13, 43), (43.8, 73.8), (74.6, 104.6))):
        for x0, x1 in ((-4, 21.6), (22.4, 43)):
            o = H(rr(x0, y0, x1, y1, .8), -1.4, -.08, 'frame', 0); P.append(bevel(o, .1, 2, 30))
            P += [H([(x+a*.9-b*.28, y+a*.9*t+b*.28*t) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))][::1], -.2, .06, 'steel', 0) for i, x in enumerate(np_range(max(x0, 0)+2.2, x1-1.6, 2.6)) for j, y in enumerate(np_range(y0+2.2, y1-1.6, 2.6)) for t in ((1,) if (i+j) % 2 else (-1,))]
            P += [bolt((x, y, -.15), Z, .5, .16, 'steel', 'socket') for x in ({x0+1.1, x1-1.1} if x0 > 0 else {x1-1.1}) for y in (y0+1.1, y1-1.1)]
    g = H(rr(43.8, 13, 52.6, 104.6, .6), -1.4, -.1, 'frame', 0); cut(g, H(rr(45, 14.4, 51.4, 103.2, .5), -1, 2, 'dark', 0)); P.append(bevel(g, .1, 2, 30)); P += [H(rect(45.1, 15+k*1.9, 51.3, 15.7+k*1.9), -1.1, -.15, 'steel', .08, 1) for k in range(47)]
    sill = H([(-3, .1), (63.2, .1), (63.2, 3.9), (39.6, 4), (39.6, 12.2), (-3, 12.2)], -1.6, -.05, 'steel', .1); P.append(sill); P += [H(rr(-4, 1.2+k*2.1, 38.6, 1.9+k*2.1, .3), -.2, .1, 'steel', .08, 1) for k in range(5)]
    # ---- door side: jamb with a rubber edge, inner post full of lamps' ballast boxes
    P += [H([(39.3, .1), (63.4, .1), (63.4, 4), (62.6, 20), (53.4, 20), (43.8, 15.4), (43.8, 12.2), (41.6, 11.6), (40.4, 5.4), (39.3, 4.2)], -1, 128.2, 'paint', .3, 3)]
    P += [H(rr(38.9, .5, 40.1, 3.9, .3), 0, 128, 'rubber', .15)]+[H(rr(41.0, -.12, 61, .4, .1), z, z+34, 'frame', .08, 1) for z in (6, 46, 86)]+[H(rr(43, -.35, 59, .2, .1), z+4+k*4.4, z+6.4+k*4.4, 'dark', .1, 1) for z in (6, 46, 86) for k in range(6)]+[bolt((x, -.12, z+d), OUT_, .45, .3) for x in (42, 60) for z in (6, 46, 86) for d in (1.2, 32.8)]
    v = Vector((53.4-43.8, 20-15.4)).normalized(); fr = Matrix(((-v.x, -v.y, 0), (-v.y*-1*-1, v.x, 0), (0, 0, 1)))   # slanted face behind the jamb
    m = Matrix.Translation((48.6, 17.7, 0)) @ Matrix.Rotation(math.atan2(v.y, v.x)+math.pi, 4, 'Z'); q = [F(rr(-4.4, z, 4.4, z+20, .5), .2, -.6, 'frame', .15) for z in (8, 31, 77, 100)]+[F(rr(-3.4, z+2+k*3.4, 3.4, z+3.6+k*3.4, .6), -.5, -.95, 'dark', .1, 1) for z in (8, 31, 77, 100) for k in range(5)]
    q += [F(rr(-4.4, 53, 4.4, 75, .5), .2, -1.0, 'frame', .2), F(rr(-3.2, 62, 3.2, 73, .4), -.9, -1.5, 'dark', .12), F(rr(-2.6, 55, 2.6, 60, .3), -.9, -1.3, 'lamp', .06, 1)]+[F(rr(-2.2, 63.4+k*3.2, 2.2, 65.6+k*3.2, .5), -1.4, -2.0, 'accent' if k == 2 else 'steel', .2) for k in range(3)]; P += moved(q, m)
    # ---- side wall: dark core, then plates in bays between bolted ribs
    P += [W([(18, -1), (118, -1), (118, 130), (18, 130)], XW+8, XW+3.2, 'dark', 0)]
    def bay(y0, y1, z0, z1, m='paint', d=1.2, holes=(), e=.22): o = w(rr(y0, z0, y1, z1, .8, 3), 4, d, m, 0); [cut(o, C(rr(*h, .8, 3), -d+2.0)) for h in holes]; P.append(bevel(o, e, 3, 30))
    for y in (28.6, 44.6, 92.4, 108.2):   # ribs from the floor to the ceiling
        P += [w([(y-1.6, -.5), (y+1.6, -.5), (y+1.6, 129), (y-1.6, 129)], 4, 3.4, 'frame', .35, 3)]+[w(rr(y-2.2, z, y+2.2, z+7, .6), 2, 4.1, 'frame', .25, 3) for z in (0, 34, 78, 120)]+[bolt((XW-4.05, y, z+3.5), IN, .7, .4) for z in (0, 34, 78, 120)]
        P += [W([(y-1.4, 128), (y+1.4, 128), (y+1.4, 116), (y, 114), (y-1.4, 116)], XW-3.2, XW-5.0, 'steel', .2)]
    # kick plates, yellow lower plates, pale upper ones
    for y0, y1 in ((20.4, 26.6), (30.8, 42.4), (46.8, 90.2), (94.6, 106.0)):
        P += [w(rr(y0, .2, y1, 11, .5, 3), 4, 2.4, 'frame', .3, 3)]+[bolt((XW-2.35, y, 5.6), IN, .55, .35) for y in ({y0+1.6, y1-1.6})]
    bay(20.4, 26.6, 12, 50); bay(20.4, 26.6, 51, 127); bay(30.8, 42.4, 12, 50, holes=[(32.4, 16, 40.8, 34)]); bay(30.8, 42.4, 51, 88, 'accent', 1.0); bay(30.8, 42.4, 89, 127, holes=[(32.4, 94, 40.8, 122)])
    bay(94.6, 106.0, 12, 50, holes=[(96.2, 16, 104.4, 34)]); bay(94.6, 106.0, 51, 88, 'accent', 1.0); bay(94.6, 106.0, 89, 127, holes=[(96.2, 94, 104.4, 122)])
    for y0 in (32.4, 96.2): P += [w(rr(y0+.4, 16.8+k*2.9, y0+8, 18.4+k*2.9, .5, 3), 1, .7, 'frame', .15) for k in range(6)]+[bevel(cyl('pipe', (XW-.1, y0+1.6+k*2.6, 93.6), Z, .85, 28.8, 16, c), .05, 1) for k, c in enumerate(('steel', 'rubber', 'steel'))]+[w(rr(y0+.2, z, y0+8.2, z+1.6, .2, 2), 1, 1.0, 'frame', .15) for z in (98, 107, 116)]
    for y0 in (30.8, 94.6):   # signs, stencilled numbers' plates, hand holds
        P += [w(rr(y0+1.6, 70, y0+10, 85, .5, 3), 0, 1.5, 'dark', .1), w(rr(y0+2.4, 77.4, y0+9.2, 84, .3, 2), 0, 1.7, 'lamp', .05, 1)]+[w(rr(y0+2.4, 71+k*1.9, y0+9.2, 72+k*1.9, .3, 2), 0, 1.7, 'frame', .06, 1) for k in range(3)]
        P += [bolt((XW-1.15, y, z), IN, .45, .3, 'steel', 'socket') for y in (y0+1, y0+10.4) for z in (13.2, 48.8, 52.4, 86.6, 90.4, 125.6)]
    # middle bay: lower machine cover, control desk round the game's screen, window-like vent on top
    bay(46.8, 90.2, 12, 46, holes=[(50, 16, 66, 42), (71, 16, 87, 42)]); P += [w(rr(50.6, 17+k*3.1, 65.4, 18.8+k*3.1, .6, 3), .4, .8, 'frame', .15) for k in range(8)]
    P += [disc((XW-.0, 79, 29), IN, 7.2, .7, 'frame', .2, 48), disc((XW-.6, 79, 29), IN, 5.4, .5, 'dark', .15, 40), disc((XW-1.0, 79, 29), IN, 1.8, .7, 'steel', .2, 24)]+[W([(79+math.cos(t)*r-math.sin(t)*u, 29+math.sin(t)*r+math.cos(t)*u) for r, u in ((1.6, -.35), (6.6, -.35), (6.6, .35), (1.6, .35))], XW-.8, XW-1.5, 'steel', .1, 1) for t in round_(5)]
    bay(46.8, 90.2, 47, 86, 'accent', 1.0, holes=[(55.6, 55.4, 82, 79)])
    # desk: frame with a lip, the screen of the game lies at x = 53.0, so everything stands round it
    fr = w(rr(54.6, 54.4, 83, 80, 1.6), 2, 2.8, 'frame', 0); cut(fr, W(rr(58.8, 60.3, 78.8, 73.9, .5, 3), XW+.55, XW-9, 'dark', 0)); P.append(bevel(fr, .3, 3, 30)); P += [W(rr(58.6, 60.1, 79, 74.1, .4, 3), XW+.9, XW+.4, 'screen', 0)]
    P += [w([(56, 75.2), (81.6, 75.2), (81.6, 77.8), (56, 77.8)], 0, 4.8, 'frame', .4, 3)]+[w(rr(58.6+k*2.6, 56.2, 60.4+k*2.6, 58.6, .4, 3), -2.6, 3.5, 'lamp' if k in (1, 5) else 'steel', .18) for k in range(8)]+[bolt((XW-2.75, y, z), IN, .45, .14, 'steel', 'socket') for y in (56.2, 81.4) for z in (56, 66.5, 78.6)]
    P += [w(rr(48.2, 57, 53, 77, .6, 3), 0, 1.8, 'frame', .2), w(rr(49.2, 59, 52, 66, .4, 3), 0, 2.2, 'dark', .1), W(rr(50, 61.6, 51.2, 64.8, .3, 3), XW-2, XW-3.4, 'accent', .2), w(rr(49.2, 69, 52, 75, .4, 3), 0, 2.1, 'lamp', .06, 1), w(rr(84.6, 57, 89, 77, .6, 3), 0, 1.8, 'frame', .2)]+[w(rr(85.6, 59.2+k*3.4, 88, 60.8+k*3.4, .5, 3), 0, 2.1, 'dark', .1) for k in range(5)]
    bay(46.8, 90.2, 87, 127, holes=[(50, 91.4, 87, 122.6)]); P += [w(rr(50.8, 92.6+k*3.7, 86.2, 94.8+k*3.7, .8, 3), 1.2, .6, 'frame', .2) for k in range(8)]+[w(rr(67.4, 91.8, 69.6, 122.2, .3, 3), 1, 1.0, 'steel', .2)]
    P += [bolt((XW-1.15, y, z), IN, .5, .32) for y in (48.2, 88.8) for z in (13.6, 44.4, 48.6, 84.4, 88.6, 125.4)]
    # hand rail
    P += [tube('rail', [(XW-1.6, 31.4, 53.6), (XW-4.6, 32.0, 53.6), (XW-4.8, 33.4, 53.6), (XW-4.8, 41, 53.6), (XW-4.6, 42, 53.6), (XW-1.6, 42.4, 53.6)], .8, 'steel', 1, 14), tube('rail', [(XW-1.6, 94.8, 53.6), (XW-4.6, 95.4, 53.6), (XW-4.8, 96.8, 53.6), (XW-4.8, 104, 53.6), (XW-4.6, 105, 53.6), (XW-1.6, 105.6, 53.6)], .8, 'steel', 1, 14)]
    # ---- back wall with a slanted corner
    solid_from = len(P)
    B = lambda q, y0, y1, m, e=.15, s=2, tp=0: F([(x, z) for x, z in q], y0, y1, m, e, s, tp)
    P += [B(rect(-3, -1, 48, 130), 128, 125.4, 'dark', 0), H([(47.4, 124.6), (54.6, 117.2), (54.6, 111), (62, 111), (62, 120), (56, 129), (47.4, 131)], -1, 129.6, 'frame', .3, 3)]
    def back(x0, x1, z0, z1, m='paint', y=122.4, holes=()): o = B(rr(x0, z0, x1, z1, .9, 3), 127, y, m, 0); [cut(o, F(rr(*h, .9, 3), y+2.6, 80, 'dark', 0)) for h in holes]; P.append(bevel(o, .25, 3, 30))
    P += [B(rr(-4, .2, 46.6, 11, .5, 3), 127, 120.8, 'frame', .3, 3)]+[bolt((x, 120.8, 5.6), OUT_, .6, .4) for x in (6, 20, 34, 44)]
    back(25, 46.6, 12, 64, holes=[(28.4, 16, 43.2, 44)]); back(25, 46.6, 65, 127, holes=[(28.4, 92, 43.2, 122)]); back(-4, 24, 12, 34, 'accent'); back(-4, 24, 101, 127, 'accent'); back(-4, 24, 35, 100, 'frame', 121.4, [(-9, 40, 19, 95)])
    P += [B(rr(29, 17+k*3.2, 42.6, 18.8+k*3.2, .6, 3), 125, 123, 'frame', .15) for k in range(8)]+[bevel(cyl('pipe', (30.6+k*3.4, 123.8, 91.6), Z, r, 30.8, 18, c), .05, 1) for k, (r, c) in enumerate(((1.2, 'steel'), (1.0, 'rubber'), (1.4, 'frame'), (.9, 'steel')))]+[B(rr(28.6, z, 43, z+1.8, .3, 3), 125, 122.0, 'frame', .15) for z in (95, 106, 117)]
    # locked rear hatch in the middle: two leaves with a bar and a wheel
    P += [B(rr(.25, 40.6, 18.6, 94.6, .8, 3), 125, 122.8, 'paint', .25, 3), B(rr(3, 74, 16, 91, .8, 3), 123, 122.2, 'frame', .2), B(rr(4, 75, 15, 90, .6, 3), 122.4, 122.0, 'dark', .08, 1), B(rr(3, 44, 16, 58, .8, 3), 123, 122.2, 'frame', .2)]+[B(rr(4.4, 45.6+k*2.5, 14.6, 46.9+k*2.5, .5, 3), 122.4, 121.9, 'dark', .1, 1) for k in range(5)]
    P += [B([(x, 76+k*3.6) if t == 0 else (x, 77.4+k*3.6) for x, t in ((4.4, 0), (14.6, 0), (14.6, 1), (4.4, 1))], 122.3, 121.5, 'steel', .15) for k in range(4)]+[B(rr(-4, 63.4, 17.4, 69.4, 1, 3), 123, 120.6, 'frame', .3, 3), disc((0, 120.8, 66.4), OUT_, 5.6, 1.0, 'accent', .3, 40), disc((0, 120, 66.4), OUT_, 3.6, 1.0, 'steel', .3, 6)]
    P += [B(rr(18.9, z, 22.6, z+7, .6, 3), 123, 120.6, 'steel', .3, 3) for z in (46, 82)]+[bolt((x, 122.35, z), OUT_, .5, .32) for x, z in ((26.6, 13.6), (45, 13.6), (26.6, 62.4), (45, 62.4), (26.6, 66.6), (45, 66.6), (26.6, 125.4), (45, 125.4), (22.4, 13.6), (22.4, 32.4), (22.4, 102.6), (22.4, 125.4))]+[bolt((21.4, 121.35, z), OUT_, .5, .32) for z in (37, 60, 75, 98)]
    P += [B(rr(28, 48, 43.6, 61, .8, 3), 123, 121.8, 'frame', .2), B(rr(29.4, 49.4, 36, 59.6, .4, 3), 122, 121.5, 'lamp', .06, 1), B(rr(37.4, 49.4, 42.2, 59.6, .4, 3), 122, 121.5, 'dark', .1), B(rr(27.6, 69, 44, 88, .8, 3), 123, 121.9, 'frame', .2)]+[B(rr(29.4, 71+k*2.8, 42.2, 72.4+k*2.8, .6, 3), 122, 121.5, 'dark', .1, 1) for k in range(6)]
    if glass:
        for o in P[solid_from:]: [bpy.data.objects.remove(q) for q in (o if isinstance(o, list) else [o])]
        P = P[:solid_from]+window_wall()
    # ---- ceiling: ring beam with the lamp troughs, raised middle with a fan and ducts
    ringq = [(-3, 12.4), (63, 12.4), (66, 111), (57, 131), (-3, 131)]; o = H(ringq, 128.4, 142, 'frame', 0); cut(o, H([(-9, 24), (29, 24), (36.6, 32), (36.6, 100), (29, 108), (-9, 108)], 120, 150, 'dark', 0)); P.append(bevel(o, .4, 3, 30))
    for y0 in (26.4, 92.4): P += [bevel(loft('trough', [[(x, y, z) for x, z in ((43.9, 129.2), (43.9, 127.6), (42.8, 127.6), (40.3, 130.8), (39.4, 130.8), (39.4, 132.6), (41, 132.6))] for y in (y0, y0+12)], 'frame'), .1, 1)]+[H(rr(38.9, y, 44.6, y+.9, .2, 2), 127.0, 131.8, 'steel', .15) for y in (y0-.4, y0+11.5)]
    P += [H(rr(x0, y0, x1, y1, .8, 3), 128.8, 127.6, 'paint', .2, 3) for x0, y0, x1, y1 in ((37.6, 41, 51.8, 64.6), (37.6, 65.8, 51.8, 89.6), (38.2, 106.6, 51, 116.6), (3, 110, 34, 122), (30, 13.4, 43, 22.6))]+[H(rr(39.6, y+k*3, 49.8, y+1.4+k*3, .5, 3), 127.8, 127.3, 'dark', .1, 1) for y in (44, 69) for k in range(6)]
    P += [bolt((x, y, 127.65), (0, 0, -1), .5, .32) for x in (38.8, 50.6) for y in (42.2, 63.4, 67, 88.4)]
    top = H([(-3, 12), (62, 12), (65, 111), (56, 131), (-3, 131)], 141.8, 145, 'dark', 0); P.append(top); P += [H(rr(-4, 25.6+k*16.6, 35.6, 28.4+k*16.6, .4, 3), 142.4, 138.2, 'frame', .35, 3) for k in range(6) if k not in (2, 3)]
    P += [ring(16.2, 18.6, 136.6, 142.4, 'frame', .4, 64)[0] if False else None]; P.pop()
    fan = [ring(16.2, 18.8, 136.4, 142.4, 'frame', .4, 64), disc((0, 0, 139.4), (0, 0, -1), 4.4, 2.4, 'steel', .5, 36), disc((0, 0, 137.2), (0, 0, -1), 2.0, .6, 'frame', .2, 24)]+[ring(r, r+.7, 136.6, 137.3, 'steel', .12, 56) for r in (7, 10.4, 13.6)]
    for t in round_(8): fan.append(moved([H(rr(3.6, -.5, 17, .5, .2, 2), 136.9, 137.8, 'steel', .15)], Matrix.Rotation(t, 4, 'Z'))[0])
    for t in round_(6, .3): fan.append(moved([loft('blade', [[(r, w0*u, 140.4+w0*u*.32+d) for u, d in ((-1, 0), (1, 0), (1, .35), (-1, .35))] for r, w0 in ((3.8, 2.4), (9, 4.0), (15.6, 4.8))], 'dark')], Matrix.Rotation(t, 4, 'Z'))[0])
    P += moved(fan, Matrix.Translation((0, 67, 0)))
    P += [tube('duct', [(x, 24.4, 139.6), (x, 30, 139.6), (x, 60, 139.6), (x, 107.6, 139.6)], r, m, 2, 16) for x, r, m in ((23.6, 1.7, 'steel'), (27.8, 1.2, 'rubber'), (31.4, 1.5, 'frame'))]+[H(rr(20.8, y, 34, y+2.2, .4, 3), 141.8, 137.2, 'frame', .25) for y in (40, 62, 84, 98)]
    # ---- over the door: lintel, display hood round the floor number
    P += [F(rect(-3, 128.2, 63.2, 165.8), 12.6, .2, 'frame', .35, 3)]
    for x0, x1 in ((-4, 19.4), (20.4, 41), (42, 61.6)): P += [F(rr(x0, 132, x1, 162, 1, 3), .8, -.5, 'paint', .2, 3)]+[bolt((x, -.5, z), OUT_, .6, .4) for x in {max(x0+1.6, 1.6), x1-1.6} for z in (133.6, 160.4)]
    P += [F(rr(23, 136+k*4, 38.4, 138+k*4, .9, 3), -.3, -.95, 'dark', .15) for k in range(6)]
    o = H(rect(-3, 12.3, 24.4, 17.6), 131.6, 143.2, 'frame', 0); cut(o, H(rect(-9, 14.6, 22.2, 30), 132.9, 142.1, 'dark', 0)); P.append(bevel(o, .3, 3, 30)); P += [H(rect(-3, 14.2, 22.6, 14.62), 132.6, 142.4, 'dark', 0)]+[bolt((23.3, 17.6, z), Y, .4, .25) for z in (133.4, 141.6)]
    # ---- outside: roof, side and back, seen when the cabin leaves
    P += [H(inset(base, .3), 145, 166, 'frame', .5, 3), H(rr(-4, 20, 56, 112, 2, 3), 165.8, 167, 'paint', .3, 3), W([(4.2, -1), (110.6, -1), (110.6, 146), (4.2, 146)], XW+7.6, 62.1, 'frame', .3, 3)]+([] if glass else [F(rect(-3, -1, 46, 146), 134.6, 127.6, 'frame', 0)])
    for y0, y1, z0, z1 in ((8, 40, 4, 66), (42, 76, 4, 122), (78, 108, 4, 66), (8, 40, 70, 122), (78, 108, 70, 122)): P += [W(rr(y0, z0, y1, z1, 1.5, 3), 61.9, 62.9, 'paint', .25, 3)]+[bolt((62.9, y, z), X, .7, .45) for y in (y0+2, y1-2) for z in (z0+2, z1-2)]
    P += [W(rr(48, 60, 70, 86, 1, 3), 62.7, 63.1, 'lamp', .1, 1)]+[W([(50+k*4.4, 74), (52.4+k*4.4, 74), (55.4+k*4.4, 84), (53+k*4.4, 84)], 63, 63.3, 'dark', .04, 1) for k in range(4)]+[W(rr(14, 14+k*6, 34, 17+k*6, 1.2, 3), 62.7, 63.35, 'frame', .2) for k in range(7)]+[W(rr(84, 78+k*6, 102, 81+k*6, 1.2, 3), 62.7, 63.35, 'frame', .2) for k in range(6)]
    G = lambda q, y0, y1, m, e=.25: F(q, y0, y1, m, e, 3)   # facing +y
    if not glass: P += [G(rr(20, 20, 44, 60, 1.5, 3), 134.2, 135.6, 'accent'), G(rr(20, 64, 44, 120, 1.5, 3), 134.2, 135.6, 'accent'), G(rr(-4, 20, 17.6, 120, 1.5, 3), 134.2, 135.2, 'paint')]+[G(rr(-4, 28+k*8, 15, 32+k*8, 1.4, 3), 135, 136, 'frame') for k in range(11)]+[bolt((x, 135.6, z), Y, .7, .45) for x in (22, 42) for z in (22, 58, 66, 118)]
    P += [H(base, 146, 149.5, 'paint', .4, 3)]
    return halfx(join('elevator', P))
def cabin_glass(): return cabin(True)
def window_wall():
    """back of the glass cabin: a low wall and a beam that follow the rounded corner, slim posts between them"""
    out = [(66.6, 111), (66, 119.2), (58.8, 131.4), (47.6, 135.4), (-4, 135.4)]; inn = [(-4, 122.6), (47.3, 122.6), (52.2, 120.4), (54.8, 116), (55, 111)]; ring_ = lambda d: [(x-(d if x > 40 else 0), y-d) for x, y in out]+[(x-(-d if x > 40 else 0), y+d) for x, y in inn]
    P = [H(ring_(0), z0, z1, m, e, 3) for z0, z1, m, e in ((-1, 17, 'paint', .4), (131.8, 146, 'paint', .4))]+[H(ring_(-.35), z0, z1, 'frame', .2, 3) for z0, z1 in ((3, 5.4), (134, 136))]+[H(ring_(1.6), z0, z1, 'frame', .3, 3) for z0, z1 in ((16.6, 18.6), (130.2, 132))]
    pane = lambda d: [(61.4-d, 110.3), (60-d, 119.3-d*.4), (55-d*.7, 126.3-d*.7), (47-d*.3, 129.3-d), (-4, 129.3-d)]; P += [H(pane(-1.4)+pane(1.4)[::-1], z0, z1, 'rubber', .15) for z0, z1 in ((18.4, 19.6), (129.4, 130.6))]
    for x, y in ((55, 126.4), (60, 119.4), (47, 129.4), (61.2, 111.4)): P += [H(rr(x-.9, y-.9, x+.9, y+.9, .4, 3), 17, 132, 'steel', 0)]+[H(rr(x-1.5, y-1.5, x+1.5, y+1.5, .6, 3), z0, z1, 'frame', .15) for z0, z1 in ((18, 22), (127, 131))]
    B = lambda q, y0, y1, m, e=.15, s=2: F(q, y0, y1, m, e, s)
    P += [B(rr(-4+0*k, 7, 14, 14.6, .8, 3), 123, 121.9, 'frame', .2) for k in (0,)]+[B(rr(18, 7, 44, 14.6, .8, 3), 123, 121.9, 'accent', .2)]+[B(rr(-3, 8.4+k*2, 12, 9.4+k*2, .4, 3), 122.4, 121.5, 'dark', .1, 1) for k in range(3)]+[bolt((x, 122, z), OUT_, .5, .32) for x in (19.4, 42.6) for z in (8.2, 13.4)]
    # rail to lean on, in front of the pane
    P += [bevel(cyl('rail', (-3, 118.6, 44), X, 1.1, 46, 20, 'steel'), .05, 1)]+[B(rr(x-1, 42.8, x+1, 45.2, .4, 3), 129, 118.2, 'frame', .2) for x in (6, 40)]
    G = lambda q, y0, y1, m, e=.25: F(q, y0, y1, m, e, 3); P += [G(rr(-4+22*k, 6, 14+22*k+(4 if k else 0), 14.4, 1, 3), 135, 136.2, 'frame' if k else 'accent') for k in (0, 1)]+[G(rr(-4, 137.6, 40, 143.6, 1, 3), 135, 136.2, 'frame')]+[G(rr(1+k*6, 139, 4.6+k*6, 142.2, .8, 3), 136, 136.7, 'dark') for k in range(6)]
    return P
def np_range(a, b, d): n = max(1, int((b-a)/d)); return [a+(b-a)*k/n for k in range(n+1)]
UV = ((0, 0), (1, 0), (1, 1), (0, 1))
def cabin_screens():
    """the screens and lamps of the game, where it has them"""
    yield ('textures/common/entitygui2', (21.7, 14.8, 133.3), (-21.7, 14.8, 133.3), (-21.7, 14.8, 141.7), (21.7, 14.8, 141.7), UV); yield ('textures/common/entitygui', (53, 78.2, 60.9), (53, 59.4, 60.9), (53, 59.4, 73.3), (53, 78.2, 73.3), UV)
    for y in (27.4, 93.4): yield ('textures/base_light/striplight3', (42.7, y, 129.6), (42.7, y+10, 129.6), (40.5, y+10, 132.3), (40.5, y, 132.3), UV); yield ('textures/base_light/striplight3', (-42.7, y+10, 129.6), (-42.7, y, 129.6), (-40.5, y, 132.3), (-40.5, y+10, 132.3), UV)
def cabin_glass_screens():
    yield from cabin_screens(); p = [(61.4, 110.3), (59.9, 119.3), (55, 126.3), (47, 129.3), (-47, 129.3), (-55, 126.3), (-59.9, 119.3), (-61.4, 110.3)]; u = (1, .93, .87, .81, .2, .14, .07, 0)
    for a, b, v, w in zip(p, p[1:], u, u[1:]): yield ('textures/glass/glass1', (*a, 18.9), (*b, 18.9), (*b, 129.9), (*a, 129.9), ((v, 0), (w, 0), (w, 1), (v, 1)))
CABIN = [((-63.4, 0, -15.9), (63.4, 112, 0)), ((-58, 112, -15.9), (58, 135, 0)), ((-63, 0, 128), (63, 13, 165)), ((-63, 12, 141), (63, 135, 166)), ((-48, 122, 0), (48, 135, 141))]+[b for s in (-1, 1) for b in (((min(s*51.6, s*63.4), 18, 0), (max(s*51.6, s*63.4), 118, 141)), ((min(s*39.3, s*63.4), 0, 0), (max(s*39.3, s*63.4), 12, 128)), ((min(s*44, s*63.4), 12, 0), (max(s*44, s*63.4), 18, 141)), ((min(s*48, s*60), 116, 0), (max(s*48, s*60), 131, 141)))]

# ---- corner computer desk, 78 x 91 x 90: two towers on the left, screens in the corner, open towards the front right ----
def desk(low=False):
    """low = without the two computer towers: a second work top lies in their place"""
    P = []
    # carcass: rear wall, corner, underframe
    P += [H([(-35, 11.9), (-20.8, 12.5), (-1.9, 31.2), (39.4, 31.2), (39.4, 44.1), (-34.4, 44.1)], 60.5, 83.6, 'paint', .4, 3), H([(-35, -1.6), (-19.8, -1.6), (-19.8, 22), (-4.4, 35.4), (39.4, 35.4), (39.4, 44.2), (-34.8, 44.2)], .1, 35, 'dark', .3), H([(-35, -1.6), (-19.8, -1.6), (-19.8, 35.4), (39.4, 35.4), (39.4, 44.2), (-34.8, 44.2)], 34.9, 61, 'dark', .3)]
    P += [H([(-34.9, 1), (-18.6, 1), (-18.6, 22.4), (-3.6, 35.6), (39.3, 35.6), (39.3, 44.1), (-34.9, 44.1)], .05, 4, 'frame', .3)]
    # side panel at the right end, slanted like a gusset
    q = [(25.4, .1), (36, .1), (44.6, 6), (44.6, 83.4), (30.6, 83.4), (30.6, 62.4), (22.6, 38), (3.4, 36.6), (3.4, 34.6), (15, 33), (25.4, 22)]; o = W(q, 37.0, 39.5, 'paint', 0); cut(o, W(rr(28.6, 6, 34, 30, 1.4), 38.9, 45, 'dark', 0), W(rr(34.6, 48, 42.6, 78, 1.4), 38.9, 45, 'dark', 0)); P.append(bevel(o, .3, 3, 30))
    P += [W(rr(29.3, 7.6+k*3.6, 33.3, 9.6+k*3.6, .7, 3), 38.6, 39.3, 'frame', .15) for k in range(6)]+[W(rr(35.4, 49+k*3.5, 41.8, 50.9+k*3.5, .8, 3), 38.6, 39.3, 'frame', .15) for k in range(8)]+[bolt((39.45, y, z), X, .6, .4) for y, z in ((27, 3), (43, 8), (43, 44), (36, 80), (43, 81.6), (26.6, 38), (33, 61))]
    # desk top with a rubber edge
    top = [(-19.6, -46.1), (-5.6, -46.1), (-4.4, -45.4), (-4.4, -9.2), (6.5, 1.8), (37.6, 1.8), (39.2, 2.8), (39.2, 36), (-19.6, 36)]; P += [H(top, 34.5, 36.7, 'lamp', .3, 3), H([(x+(.35 if x > -10 else 0), y-(.35 if y < 10 else 0)) for x, y in top], 35.0, 36.1, 'rubber', .25, 3)]
    P += [H([(-18.8, -44.8), (-6.4, -44.8), (-6.4, -8.6), (5.8, 3.8), (37.4, 3.8), (37.4, 30), (-18.8, 30)], 36.4, 36.95, 'frame', .12)]
    # knee side: panels under the top
    P += [W(rr(-44.8, 1, -24, 32, 1, 3), -19.2, -17.4, 'paint', .3, 3), W(rr(-22.6, 1, -2, 32, 1, 3), -19.2, -17.4, 'paint', .3, 3)]+[W(rr(-42+k*2.6, 6, -40.4+k*2.6, 26, .6, 3), -17.5, -17.1, 'dark', .1, 1) for k in range(6)]+[bolt((-17.4, y, z), X, .5, .32) for y in (-43.4, -25.4, -21.2, -3.4) for z in (2.6, 30.4)]
    P += [W(rr(-20, 17, -5, 27, .8, 3), -17.6, -16.8, 'frame', .2), W(rr(-15, 21, -10, 22.6, .7, 3), -16.9, -16.4, 'steel', .15), W([(-45.6, 25.6), (-44, 25.6), (-44, 34.6), (-45.6, 34.6)], -19, -6.4, 'frame', .15), W([(-26, 28), (-24, 26), (-24, 34.6), (-26, 34.6)], -19, -8, 'frame', .15)]
    P += [F(rr(4, 6, 20, 30, 1, 3), 35.6, 34.4, 'paint', .25, 3), F(rr(21.4, 6, 36.4, 30, 1, 3), 35.6, 34.4, 'paint', .25, 3)]+[F(rr(6, 9+k*2.8, 18, 10.6+k*2.8, .7, 3), 34.6, 34.0, 'dark', .1, 1) for k in range(7)]+[tube('cable', [(24+k*3, 34.2, 28), (24.5+k*3, 32.6, 25), (25+k*3, 32.6, 14), (24.4+k*3, 34.2, 9)], .5, 'rubber', 1.4, 10) for k in range(3)]
    # ---- towers: body, slanted cap, recessed front with plug-in units
    for k, (y0, y1) in enumerate(((-46, -29.4), (-17.9, -1.5))):
        if low: P += [H([(-38.3, y0+2.2), (-36.6, y0), (-20.4, y0), (-17.6, y0+3.8), (-17.6, y1-3.8), (-20.4, y1), (-36.6, y1), (-38.3, y1-2.2)], .1, 37, 'paint', .3, 3)]; continue
        m = (y0+y1)/2; body = H([(-38.3, y0+2.2), (-36.6, y0), (-20.4, y0), (-17.6, y0+3.8), (-17.6, y1-3.8), (-20.4, y1), (-36.6, y1), (-38.3, y1-2.2)], .1, 85.6, 'paint' if k else 'frame', 0); cut(body, W(rr(m-4.6, 41, m+4.6, 83.4, .5, 3), -19.6, -10, 'dark', 0)); P.append(bevel(body, .3, 3, 25))
        P += [bevel(loft('cap', [[(x, y, z) for x, y in q] for q, z in (([(-38.4, y0+2), (-36.8, y0-.1), (-20.2, y0-.1), (-17.0, y0+3.8), (-17.0, y1-3.8), (-20.2, y1+.1), (-36.8, y1+.1), (-38.4, y1-2)], 85.8), ([(-38.4, y0+2), (-36.8, y0-.1), (-20.2, y0-.1), (-17.0, y0+3.8), (-17.0, y1-3.8), (-20.2, y1+.1), (-36.8, y1+.1), (-38.4, y1-2)], 88.6), ([(-37.6, y0+3), (-36, y0+1.2), (-21, y0+1.2), (-18.4, y0+4.4), (-18.4, y1-4.4), (-21, y1-1.2), (-36, y1-1.2), (-37.6, y1-3)], 90.3))], 'frame'), .25, 3, 20)]
        P += [H(rr(-34.6+j*2.6, m-4.6, -33+j*2.6, m+4.6, .7, 3), 89.9, 90.45, 'dark', .1, 1) for j in range(5)]
        # units: drives, lamps, handles; a grille with two fans below
        z = 41.7
        for j, h in enumerate((5.6, 5.6, 3.6, 3.6, 3.6, 5.6, 5.6, 6.2)):
            P.append(W(rr(m-4.3, z, m+4.3, z+h-.4, .35, 3), -20, -18.5, 'dark' if j in (2, 3, 4) else 'frame', .14))
            if j in (2, 3, 4): P += [W(rr(m-3.7, z+.7, m+1.4, z+h-1.1, .2, 2), -18.6, -18.2, 'frame', .08, 1), W(rr(m+2.0, z+1, m+3.6, z+1.8, .15, 2), -18.6, -18.25, 'accent' if (j+k) % 2 else 'lamp', .04, 1)]
            else: P += [W(rr(m-3.6+i*1.5, z+.8, m-2.7+i*1.5, z+h-1.2, .35, 3), -18.6, -18.3, 'dark', .08, 1) for i in range(3)]+[W(rr(m+1.4, z+h/2-.9, m+3.7, z+h/2+.5, .3, 2), -18.6, -18.15, 'lamp' if (j+k) % 3 == 0 else 'steel', .06, 1)]
            P += [bolt((-18.45, y, z+(h-.4)/2), X, .28, .1, 'steel', 'socket') for y in (m-4, m+4)]; z += h
        for s, y in ((-1, y0), (1, y1)):   # side covers
            P += [F(rr(-35, 44, -22.4, 82, 1, 3), y, y+s*.12, 'paint' if k else 'frame', .1)]+[F(rr(-33+j*2.4, 60, -31.6+j*2.4, 78, .6, 3), y, y+s*.2, 'dark', .06, 1) for j in range(4)] if not (k == 0 and s > 0) else []
        P += [bolt((-17.55, y, z), X, .42, .28) for y in (y0+4.6, y1-4.6) for z in (39.6, 84.4)]+[tube('lead', [(-26-j*2.5, m, 89.9), (-26-j*2.5, m+3, 92.2 if 0 else 90.4), (-26-j*2.5, m+3.6, 89.9)], .3, 'rubber', .5, 8) for j in range(0)]
    # between the towers: cabling
    if low:
        P += [H(rr(-38.9, -46.4, -18.2, -.1, .9, 4), 37.0, 38.1, 'paint', .25, 3), H(rr(-37.2, -44.6, -20, -1.8, .7, 3), 37.9, 38.35, 'frame', .12), H(rect(-34, -29.6, -21.4, -17.6), 1, 36.8, 'dark', .2), F(rr(-33.8, 39.4, -21, 59.6, .8, 3), -1.4, -2.0, 'paint', .2)]+[F(rr(-31.6+k*2.6, 43, -30+k*2.6, 56, .7, 3), -1.9, -2.15, 'dark', .08, 1) for k in range(4)]+[bolt((x, -2.0, z), (0, -1, 0), .4, .25) for x in (-32.8, -22) for z in (40.6, 58.4)]+[bolt((x, y, 38.1), Z, .42, .2, 'steel', 'socket') for x in (-38, -19.1) for y in (-45.4, -23.2, -1)]
        P += [H(rr(-34.5, -43, -24, -29, .5, 3), 38.3, 39.0, 'dark', .15), H(rr(-34, -42.5, -24.5, -29.5, .4, 3), 38.8, 40.6, 'frame', .2)]+[H(rr(-33+k*1.5, -41, -32.3+k*1.5, -31, .3, 2), 40.5, 40.75, 'dark', .05, 1) for k in range(6)]+[H(rr(-35.6, -20, -22, -6, .4, 3), 38.3, 38.9, 'steel', .1)]
    else: P += [H(rect(-34, -29.6, -21.4, -17.6), 1, 84, 'dark', .2)]+[bevel(cyl('pipe', (-21.4, y, 38), Z, r, 45, 16, c), .05, 1) for y, r, c in ((-27.4, 1.0, 'steel'), (-25, .8, 'rubber'), (-22.8, .8, 'rubber'), (-20.4, 1.1, 'frame'))]+[W(rr(-29, z, -18.4, z+1.6, .3, 3), -21.6, -19.8, 'frame', .15) for z in (44, 58, 72, 81)]
    # ---- upper screens: a chamfered one in the corner, a straight one beside it (the game's screens lie in front)
    def framed(m, w, h, x0, y0, d=1.0): o = F(rr(x0-1.6, y0-1.8, x0+w+1.6, y0+h+1.6, .8, 3), 2, -d, 'frame', 0); cut(o, F(rr(x0-.1, y0-.1, x0+w+.1, y0+h+.1, .3, 3), .5, -9, 'dark', 0)); return moved([bevel(o, .22, 3, 30), F(rect(x0-.2, y0-.2, x0+w+.2, y0+h+.2), 1.4, .25, 'screen', 0), F(rr(x0+w-3, y0-1.2, x0+w-1, y0-.6, .2, 2), -d+.1, -d-.25, 'lamp', .05, 1), F(rr(x0-.4, y0+h+.9, x0+w+.4, y0+h+2.6, .4, 3), .4, -d-1.6, 'frame', .25)], m)
    a = math.atan2(28.5-14.1, -3.7+18.2); L = math.hypot(14.5, 14.4); P += framed(Matrix.Translation((-18.2, 14.1, 65.9)) @ Matrix.Rotation(a, 4, 'Z'), L, 12.3, 0, 0)
    P += framed(Matrix.Translation((0, 30.9, 0)), 18.4, 13.1, 4.3, 65.2); P += [F(rr(25.4, 63.6, 37, 79.6, .6, 3), 31.4, 30.4, 'frame', .2, 3)]+[F(rr(26.8, 65+k*2.5, 35.6, 66.4+k*2.5, .6, 3), 30.5, 30.1, 'dark', .1, 1) for k in range(4)]+[F(rr(26.8+k*3.2, 76, 29.2+k*3.2, 78.2, .4, 3), 30.5, 29.9, 'accent' if k == 1 else 'steel', .15) for k in range(3)]
    P += [H([(-35, 11.5), (-20.6, 11.5), (-1, 30.8), (39.5, 30.8), (39.5, 34), (-2.4, 34), (-22, 14.6), (-35, 14.6)], z0, z1, 'frame', .25, 3) for z0, z1 in ((60.4, 62.2), (82.2, 84))]
    # ---- sloping console with two screens and a narrow one between them (y 24.4 at z 42.9 to y 30 at z 58.8)
    d = Vector((0, 5.6, 15.9)); Ls = d.length; d.normalize(); S = Matrix((Vector(X), d.cross(Vector(X)), d)).transposed().to_4x4(); S.translation = Vector((0, 24.4, 42.9))   # x along, z up the slope, -y outwards
    P += [bevel(loft('console', [[(-18.6, 22.0, 36.7), (39, 22.0, 36.7), (39, 36, 36.7), (-3.2, 36, 36.7), (-18.6, 26, 36.7)], [(-18.6, 24.4, 39.4), (39, 24.4, 39.4), (39, 36, 39.4), (-3.2, 36, 39.4), (-18.6, 26, 39.4)], [(-18.6, 32.0, 61), (39, 32.0, 61), (39, 36, 61), (-3.2, 36, 61), (-18.6, 33, 61)]], 'paint'), .25, 3, 25)]
    P += framed(S, 13.7, Ls, -17.6, 0, .9)+framed(S, 13.7, Ls, 23.5, 0, .9)
    # middle unit: the narrow screen lies at y 26.2..27.2, z 55.7..58.3
    mid = loft('mid', [[(4.8, 22.2, 40.6), (4.8, 24.4, 60.8), (4.8, 31.4, 60.8), (4.8, 31.4, 40.6)], [(20, 22.2, 40.6), (20, 24.4, 60.8), (20, 31.4, 60.8), (20, 31.4, 40.6)]], 'frame'); cut(mid, F(rr(6.6, 52.4, 18.3, 59.6, .3, 3), 27.4, 10, 'dark', 0)); P += [bevel(mid, .3, 3, 30), loft('back', [[(6.5, 26.55, 55.2), (6.5, 27.65, 58.8), (6.5, 29, 58.8), (6.5, 29, 55.2)], [(18.4, 26.55, 55.2), (18.4, 27.65, 58.8), (18.4, 29, 58.8), (18.4, 29, 55.2)]], 'screen')]
    sl = lambda z: 22.2+(z-40.6)*2.2/20.2; P += [F(rr(7, z, 18, z+2.6, .3, 3), sl(z)+.6, sl(z)-.35, 'dark', .12) for z in (42.2, 45.6)]+[F(rr(7.8+k*2.6, 49, 9.6+k*2.6, 51, .4, 3), sl(50)+.4, sl(50)-.6, 'accent' if k == 3 else 'lamp' if k == 1 else 'steel', .18) for k in range(4)]+[F(rr(15.6, z+.6, 17, z+1.4, .2, 2), sl(z), sl(z)-.6, 'steel', .08, 1) for z in (42.2, 45.6)]
    P += [moved([bolt((x, 0, z), OUT_, .4, .25, 'steel', 'socket') for x in (-1.2, 2.6, 22) for z in (.6, 15)], S)]
    # ---- on the top: keyboards, a pad, a tray for papers
    key = lambda x, y, z=36.95, m='dark': H(rr(x, y, x+1.15, y+1.2, .18, 2), z+.3, z+.95, m, .1, 1)
    P += [H(rr(9.4, 7.4, 31.4, 16.6, .8, 3), 36.8, 37.6, 'frame', .2, 3)]+[key(10.4+k*1.42+(r % 2)*.35, 8.2+r*1.55, 37.1, 'accent' if (r, k) == (4, 0) else 'dark') for r in range(5) for k in range(14)]
    P += moved([H(rr(-9.5, -4.4, 9.5, 4.4, .8, 3), 36.8, 37.5, 'frame', .2, 3)]+[key(-8.4+k*1.42, -3.6+r*1.55, 37.0) for r in range(4) for k in range(11)]+[H(rr(-8.4, 2.8, 7.2, 3.8, .2, 2), 37.2, 37.8, 'dark', .1, 1)], Matrix.Translation((-11.4, -31, 0)) @ Matrix.Rotation(math.radians(90), 4, 'Z'))
    P += [H(rr(-17.6, -20, -7.6, -7, .6, 3), 36.8, 37.4, 'dark', .15), H(rr(-16.8, -19.2, -8.4, -7.8, .3, 3), 37.3, 37.6, 'steel', .08, 1), H(rr(32.6, 7.6, 36.6, 14, .8, 3), 36.8, 37.2, 'rubber', .15), bevel(loft('mouse', [[(34.6+r*math.cos(t)*.75, 10.6+r*math.sin(t)*1.15, z) for t in round_(20)] for r, z in ((1.7, 37.2), (1.8, 37.7), (1.4, 38.5), (.7, 38.8))], 'frame'), .06, 1, 40)]
    P += [bolt((x, y, 36.75), Z, .4, .16, 'steel', 'socket') for x, y in ((-6, -43), (-6, -12), (7, 2.9), (36.4, 2.9))]
    # ---- back (towards +y) and the long left side
    G = lambda q, d, m, e=.25: F(q, 43.9, 44.2+d, m, e, 3); P += [G(rr(-33.6, 2, 38.4, 41, 1.5, 3), .45, 'paint'), G(rr(-33.6, 47, 38.4, 82.6, 1.5, 3), .45, 'paint'), F(rect(-34, 42, 38.8, 46), 43.8, 44.35, 'dark', .1)]
    P += [G(rr(-20, 6, 25, 14, 1, 3), .7, 'frame')]+[G(rr(-18+k*4.4, 7.6, -15.4+k*4.4, 12.4, 1, 3), .85, 'dark', .1) for k in range(10)]+[G(rr(x+k*2.7, z, x+1.7+k*2.7, z+1.7, .8, 3), .62, 'dark', .08) for x in (-30, 16) for k in range(8) for z in (62, 65, 68, 71, 74)]+[bolt((x, 44.65, z), Y, .7, .4) for x in (-31.6, 36.4) for z in (4, 39, 49, 80.6)]+[G(rr(x, 77.6, x+7, 80.4, .6, 3), .8, 'lamp', .1) for x in (-28, 25)]
    K = lambda q, d, m, e=.25: W(q, -34.7, -35.0-d, m, e, 3); P += [K(rr(13.4, 48, 43, 82, 1.2, 3), .2, 'paint'), K(rr(1, 3, 43, 40, 1.2, 3), .2, 'paint')]+[K(rr(17+k*3.4, 52, 19.2+k*3.4, 77, 1, 3), .35, 'dark', .1) for k in range(7)]+[bolt((-35.2, y, z), IN, .6, .3) for y in (3, 41) for z in (5, 38)]
    return join('cpudesk1', P)
def desk_screens():
    q = lambda n, x0, y0, z0, x1, y1, z1, u=1, xu=None: ('textures/gui/remap%d' % n, (x0, y0, z0), (x1, y0 if xu is None else xu, z0), (x1, y1, z1), (x0, y1 if xu is None else y0, z1), ((0, 0), (u, 0), (u, 1), (0, 1)))
    yield q(1, -18.2, 14.1, 65.9, -3.7, 28.5, 78.2, 1, 28.5); yield q(2, 4.3, 30.9, 65.2, 22.7, 30.9, 78.3); yield q(5, 23.5, 24.4, 42.9, 37.2, 30, 58.8); yield q(3, -17.6, 24.4, 42.9, -3.9, 30, 58.8); yield q(4, 7.7, 26.2, 55.7, 17.1, 27.2, 58.3, 2)
DESK = [((-38.5, -46.2, 0), (-17, -29, 90)), ((-34, -29, 0), (-21, -18, 84)), ((-38.5, -18, 0), (-17, -1, 90)), ((-35.2, -1.6, 0), (-19, 44.8, 62)), ((-35, 12, 60), (-20, 44.8, 83.7)), ((-20, 35, 0), (39.5, 44.8, 62)), ((-1.5, 31, 60), (39.5, 44.8, 83.7)),
    ((-19.6, -46.2, 34), (-4.3, 36, 37)), ((-4.3, 1.8, 34), (39.5, 36, 37)), ([(22, 36), (30.6, 61), (36, 61), (36, 36)], -18.6, 39), ((37, 25, 0), (39.5, 44.8, 84))]
DESK += [((-20, 24, 60), (-8, 44, 83.7)), ((-8, 28, 60), (-1.4, 44, 83.7))]
# the mirrored desks (cpudesk1_f, cpudesk1a_f); their screens are numbered differently
def desk_f(low=False): o = desk(low); moved([o], Matrix.Diagonal((1, -1, 1, 1))); return o
def desk_f_screens(corner=2, wide=1, right=5, left=4, slot=3):
    q = lambda n, x0, y0, z0, x1, y1, z1, u=1, xu=None: ('textures/gui/remap%d' % n, (x1, -(y0 if xu is None else xu), z0), (x0, -y0, z0), (x0, -(y1 if xu is None else y0), z1), (x1, -y1, z1), ((0, 0), (u, 0), (u, 1), (0, 1)))
    yield q(corner, -18.2, 14.1, 65.9, -3.7, 28.5, 78.2, 1, 28.5); yield q(wide, 4.3, 30.9, 65.2, 22.7, 30.9, 78.3); yield q(right, 23.5, 24.4, 42.9, 37.2, 30, 58.8); yield q(left, -17.6, 24.4, 42.9, -3.9, 30, 58.8); yield q(slot, 7.7, 26.2, 55.7, 17.1, 27.2, 58.3, 2)
def desk_af_screens(): return desk_f_screens(1, 3, 5, 2, 4)
def mirrored(boxes): return [((a[0], -b[1], a[2]), (b[0], -a[1], b[2])) if len(q) == 2 else ([(-y, z) for y, z in q[0]][::-1], q[1], q[2]) for q in boxes for a, b in [q[:2]]]
DESK_F = mirrored(DESK); DESK_AF = mirrored([(a, (b[0], b[1], 38)) for a, b in DESK[:3]]+DESK[3:])
