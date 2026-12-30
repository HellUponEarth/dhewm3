# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Recycling: the rusty hazard door whose right leaf slides into the left one, its frame, the big hanging tank; the security camera.
The door stands in the plane x = 0 and looks the same from both sides, like the game's."""
from facility import *

FLIP = lambda q: [(y, 120-z) for y, z in q][::-1]   # the same outline upside down: both leaves are symmetric about z = 60
def ccw(q): return q if sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(q, q[1:]+q[:1])) > 0 else q[::-1]
def clip(q, r):
    """convex polygon q cut to the convex counter-clockwise polygon r"""
    for a, b in zip(r, r[1:]+r[:1]):
        side = lambda p: (b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0]); out = []
        for p, s in zip(q, q[1:]+q[:1]):
            u, v = side(p), side(s)
            if u >= 0: out.append(p)
            if u*v < 0: t = u/(u-v); out.append((p[0]+(s[0]-p[0])*t, p[1]+(s[1]-p[1])*t))
        q = out
        if not q: return []
    keep = [p for i, p in enumerate(q) if math.dist(p, q[i-1]) > .05]; return keep if len(keep) > 2 else []
def stripes(r, x0, x1, pitch=9.0, m='accent'):
    """diagonal warning stripes as thin plates inside the outline r"""
    r = ccw(r); y0, y1, z0, z1 = min(y for y, _ in r), max(y for y, _ in r), min(z for _, z in r), max(z for _, z in r); w = y1-y0; out = []
    for k in range(-int(w/pitch)-1, int((z1-z0)/pitch)+2):
        z = z0+k*pitch; q = clip([(y0-1, z-1), (y1+1, z+w+1), (y1+1, z+w+1+pitch/2), (y0-1, z-1+pitch/2)], r)
        if q: out.append(W(q, x0, x1, m, .05, 1))
    return out
def pocket(half, face, q, floor, ribs=4):
    """sunk window: sloped collar, dark floor with ribs and four screws"""
    q = ccw(q); cut(face, W(inset(q, -.2), floor, 9, 'dark', 0)); rim = loft('rim', [[(x, y, z) for y, z in inset(q, k)] for x, k in ((floor-.1, -.1), (3.72, -.1), (3.72, .5), (floor+.2, 1.6))], 'frame'); cut(rim, W(inset(q, 1.7), 0, 9, 'dark', 0)); half.append(rim)
    y0, y1, z0, z1 = min(y for y, _ in q)+1.6, max(y for y, _ in q)-1.6, min(z for _, z in q)+1.6, max(z for _, z in q)-1.6
    half.append(W(inset(q, 1.2), floor-.2, floor+.12, 'dark', 0)); half += [W(rr(y0+2.2, z0+(z1-z0)*(k+.32)/ribs, y1-2.2, z0+(z1-z0)*(k+.68)/ribs, .6, 3), floor, floor+.75, 'frame', .2) for k in range(ribs)]
    half += [stud(y, z, floor+.1, .5, .25) for y in (y0+.9, y1-.9) for z in (z0+1, z1-1)]

def haz_left():
    """outer leaf, y -64..20: two shells with the slot for the other leaf between them"""
    body = [(-64, 0), (-10, 0), (20, 30), (20, 90), (-10, 120), (-64, 120)]; hole = [(-12.5, 47.5), (0, 47.5), (6.2, 49.2), (10.8, 53.8), (12.5, 60), (10.8, 66.2), (6.2, 70.8), (0, 72.5), (-12.5, 72.5)]
    face = loft('face', [[(x, y, z) for y, z in inset(body, k)] for x, k in ((2.0, 0), (2.7, 0), (3.6, 1.3))], 'paint'); half = [W([(-63.4, .4), (-20, .4), (-20, 119.6), (-63.4, 119.6)], 0, 2.1, 'dark', 0)]
    cut(face, W(hole, 0, 9, 'dark', 0)); bed = [(-52, 47.4), (-15.4, 47.4), (-15.4, 72.6), (-52, 72.6)]; cut(face, W(bed, 2.9, 9, 'dark', 0))
    for q in ([(-59.6, 86), (-25, 86), (-25, 111), (-59.6, 111)],): pocket(half, face, q, 2.35, 5); pocket(half, face, FLIP(q), 2.35, 5)
    tri = [(-8.8, 89.6), (4.6, 89.6), (-8.8, 103.6)]
    for q in (tri, FLIP(tri)): cut(face, W(q, 2.8, 9, 'dark', 0)); half += [W(inset(ccw(q), .7), 2.7, 3.35, 'dark', .15), stud(*[sum(c)/3 for c in zip(*q)], 3.3, .9, .35)]
    half.append(bevel(face, .22, 3, 25))
    rim = W(inset(hole, -1.7), 3.4, 3.8, 'frame', 0); cut(rim, W(hole, 0, 9, 'dark', 0)); lip = W(inset(hole, -.25), 2.0, 3.7, 'steel', 0); cut(lip, W(inset(hole, .45), 0, 9, 'dark', 0)); half += [bevel(rim, .15, 2), bevel(lip, .1, 1)]
    # sunk panel behind the hole: hinge plate with six bolts, two pistons
    half += [W(rr(-50.4, 49, -17, 71, 1.4), 2.7, 3.25, 'frame', .25, 3)]+[bolt((3.25, y, z), OX, .85, .4) for y in (-46, -39, -32) for z in (54.4, 65.6)]+[bevel(cyl('piston', (3.0, -28, z), Y, .62, 10, 16, 'steel'), .1, 1) for z in (55, 65)]+[W(rr(-29.4, z-1.5, -25.4, z+1.5, .4), 3.1, 3.75, 'paint', .15) for z in (55, 65)]
    # edge guard in white, labels, straps and seams
    guard = [(17.6, 82), (17.6, 88.4), (8.6, 97.4), (6.2, 95), (14.2, 87), (14.2, 82)]; lab = [(-41, 113.2), (-25.4, 113.2), (-25.4, 117.4), (-41, 117.4)]
    for f in (lambda q: q, FLIP):
        half += [W(ccw(f(guard)), 3.4, 3.76, 'lamp', .1), W(ccw(f([(14, 75), (17.4, 75), (17.4, 80), (14, 80)])), 3.4, 3.72, 'lamp', .08, 1), W(ccw(f([(14.8, 75.9), (16.6, 75.9), (16.6, 78.2), (14.8, 78.2)])), 3.5, 3.78, 'dark', .05, 1), W(ccw(f(lab)), 3.4, 3.72, 'lamp', .08, 1), W(ccw(f([(-40.3, 113.9), (-30.4, 113.9), (-30.4, 116.7), (-40.3, 116.7)])), 3.5, 3.77, 'dark', .04, 1)]
        half += stripes([(-40.1, f([(0, 114.1)])[0][1] if f is not FLIP else 3.5), (-30.6, f([(0, 114.1)])[0][1] if f is not FLIP else 3.5), (-30.6, 116.5 if f is not FLIP else 5.9), (-40.1, 116.5 if f is not FLIP else 5.9)], 3.7, 3.84, 3.0, 'lamp')
        half += [W(ccw(f([(-3.4, 109.4), (.2, 105.8), (1.8, 107.4), (-1.8, 111)])), 3.4, 3.7, 'lamp', .08, 1), W(ccw(f([(-20.6, 78), (-17.8, 78), (-17.8, 112), (-20.6, 112)])), 3.3, 3.8, 'frame', .15), W(ccw(f([(-61.6, 77), (-12, 77), (-12, 78.6), (-61.6, 78.6)])), 3.3, 3.62, 'frame', .1, 1)]
        half += [stud(*f([p])[0], 3.55, .85, .4) for p in ((-61, 116.6), (-61, 81.6), (-61, 98), (-12.6, 116.6), (-14, 82), (11.6, 81), (-1, 77.4), (-19.2, 109), (-19.2, 81))]
    return join('hazlf', both_x(half))

def haz_right():
    """inner leaf, y -24..64: dark tongue that slides into the other one, orange part with the hand wheel"""
    edge = [(-19, 0), (40, 0), (40, 120), (-19, 120), (-24, 115), (-24, 87.5), (-17, 73.8), (-17, 46.2), (-24, 32.5), (-24, 5)]; half = []
    t = loft('tongue', [[(x, y, z) for y, z in inset(edge, k)] for x, k in ((0, 0), (1.2, 0), (1.88, 1.6))], 'frame'); up = ([(15.8, 89), (-5.4, 110), (-10, 110), (-10, 93.6), (-.6, 82)], [(18.7, 84.6), (-3.5, 77.4), (3.8, 75.6), (13.6, 71.6), (18.7, 66)])
    for q in up:
        for f in (lambda q: q, FLIP): p = ccw(f(q)); cut(t, W(p, 1.1, 9, 'dark', 0)); half += [W(inset(p, 1.0), 1.0, 1.6, 'frame', .2)]
    cut(t, cyl('c', (1.1, 1.3, 60), OX, 11.4, 9, 64, 'dark')); half += [bevel(t, .14, 2, 25), ring_x(1.3, 60, 8.8, 10.9, 1.0, 1.8, 'frame'), disc((1.0, 1.3, 60), OX, 7.9, .7, 'dark', .1, 56), disc((1.4, 1.3, 60), OX, 2.0, .42, 'steel', .1, 6)]+[strut((1.3+3*math.cos(a), 60+3*math.sin(a)), (1.3+7*math.cos(a), 60+7*math.sin(a)), 1.1, 1.6, 1.82, 'steel', .06, 1) for a in round_(3, .5)]
    half += [stud(y, z, 1.45, .7, .35) for y, z in ((-13, 6), (-13, 114), (-20, 28), (-20, 92), (-20, 12), (-20, 108), (-13, 48), (-13, 72), (-6, 99), (-6, 21))]
    face = loft('face', [[(x, y, z) for y, z in q] for x, q in ((.4, [(63.9, 0), (63.9, 120), (-10, 120), (20, 90), (20, 30), (-10, 0)]), (2.6, [(63.9, 0), (63.9, 120), (-9.4, 120), (20.4, 90.2), (20.4, 29.8), (-9.4, 0)]), (3.6, [(62.2, 1.8), (62.2, 118.2), (-5.4, 118.2), (22, 90.8), (22, 29.2), (-5.4, 1.8)]))], 'paint')
    q = [(35.4, 86), (59.4, 86), (59.4, 111), (35.4, 111)]; pocket(half, face, q, 2.0, 5); pocket(half, face, FLIP(q), 2.0, 5)
    cut(face, cyl('c', (2.3, 46, 60), OX, 15.2, 9, 80, 'dark')); half.append(bevel(face, .22, 3, 25))
    # warning panel round the wheel
    pan = [(29.4, 41.6), (61.4, 41.6), (61.4, 78.4), (33.6, 78.4), (29.4, 74.2)]; pl = W(pan, 3.4, 3.66, 'rubber', 0); cut(pl, cyl('c', (0, 46, 60), OX, 15.9, 9, 80, 'dark')); half.append(bevel(pl, .06, 1))
    j = join('st', stripes(inset(pan, .5), 3.6, 3.74, 13)); cut(j, cyl('c', (0, 46, 60), OX, 16.2, 9, 80, 'dark')); half.append(j)
    half += [ring_x(46, 60, 14.4, 16.2, 2.2, 3.85, 'frame'), disc((2.1, 46, 60), OX, 14.0, 1.0, 'frame', .2, 80), ring_x(46, 60, 9.8, 12.2, 2.9, 3.9, 'steel'), disc((2.9, 46, 60), OX, 3.6, .95, 'frame', .25, 40), disc((3.6, 46, 60), OX, 1.7, .5, 'steel', .15, 6)]+[strut((46+3*math.cos(a), 60+3*math.sin(a)), (46+10.4*math.cos(a), 60+10.4*math.sin(a)), 1.7, 3.0, 3.7, 'steel', .2) for a in round_(5, .31)]+[stud(46+13*math.cos(a), 60+13*math.sin(a), 3.05, .55, .25) for a in round_(10)]
    half += [W(rr(23.8, 50, 26.4, 70, .6), 3.4, 3.8, 'frame', .15), W(rr(24.5, 51.4, 25.7, 68.6, .4), 3.7, 3.95, 'dark', .06, 1)]
    for f in (lambda q: q, FLIP):
        half += [W(ccw(f([(40, 113.6), (54, 113.6), (54, 116.6), (40, 116.6)])), 3.4, 3.72, 'lamp', .08, 1), strut(f([(1.4, 114.4)])[0], f([(24.6, 91.2)])[0], 1.7, 3.4, 3.85, 'frame', .15), W(ccw(f([(26, 79.6), (61.6, 79.6), (61.6, 81.2), (26, 81.2)])), 3.4, 3.66, 'frame', .1, 1)]
        half += [stud(*f([p])[0], 3.55, .85, .4) for p in ((60.6, 116.4), (60.6, 83.6), (30, 115), (30, 95), (12, 114.6), (27.6, 86))]+[stud(*f([p])[0], 3.8, .5, .22) for p in ((5, 110.8), (13, 102.8), (21, 94.8))]
    return join('hazrt', both_x(half))
def ring_x(y, z, r0, r1, x0, x1, m, e=.15): o = cyl('ring', (x0, y, z), OX, r1, x1-x0, 72, m); cut(o, cyl('c', (x0-1, y, z), OX, r0, x1-x0+2, 72, m)); return bevel(o, e, 2, 30)
HAZ_LF = [([(-64, 0), (-10, 0), (20, 30), (20, 90), (-10, 120), (-64, 120)], -3.6, 3.6)]
HAZ_RT = [([(-19, 0), (64, 0), (64, 120), (-19, 120), (-24, 115), (-24, 5)], -1.9, 1.9), ((-3.6, 21, 0), (3.6, 64, 120))]

def haz_frame():
    """75 x 160 x 148: arch with a slot for the leaves, warning stripes on the inner posts, lamp housing with two screens on top"""
    out = [(80, -4), (80, 120), (56, 144), (-56, 144), (-80, 120), (-80, -4), (-56, -4), (-56, 105), (-41, 120), (41, 120), (56, 105), (56, -4)]; half = []; floor = lambda: W([(-90, -9), (90, -9), (90, 0), (-90, 0)], -9, 60, 'dark', 0)
    a = loft('arch', [[(x, y, z) for y, z in inset(out, k)] for x, k in ((4, 0), (15.6, 0), (21.6, 3.4))], 'paint'); cut(a, floor())
    seam = lambda q: cut(a, W(q, 20.6, 30, 'dark', 0))
    for s in (-1, 1):
        for z in (27, 47.6, 72.4, 98): seam([(s*y, z+d) for y, d in ((54, 0), (82, 0), (82, .7), (54, .7))][::s])
        S = lambda q: [(s*y, z) for y, z in q][::s]
        seam(S([(69.6, -5), (70.2, -5), (70.2, 121), (69.6, 121)]))
        cut(a, W(S(rr(62.2, 49.6, 66.8, 70.4, .5)), 20.4, 30, 'dark', 0))   # niche of the signal lamp at y 63..66, z 51..69
        half += [W(S(rr(61.8, z0, 67.2, z1, .3)), 21.4, 21.85, 'paint', .1, 1) for z0, z1 in ((48.6, 50.2), (69.8, 71.4))]+[W(S(rr(y, 50, y+.8, 70, .2)), 21.4, 22.0, 'frame', .1, 1) for y in (61.8, 66.4)]
        for z0, z1 in ((2, 26), (28.8, 46.6), (74, 97), (99.8, 107)):
            q = S([(60.4, z0), (68.4, z0), (68.4, z1), (60.4, z1)]); half.append(W(q, 21.4, 21.75, 'rubber', .1)); half += stripes(inset(q, .5), 21.7, 21.95, 9)
        for z0, z1 in ((4, 25), (30, 45), (76, 96)): half += [W(S(rr(71.2, z0, 75.4, z1, .8)), 21.3, 22.3, 'frame', .25, 3)]+[stud(s*73.3, z, 22.2, .7, .35) for z in (z0+2, z1-2)]
        half += [W(S([(70.8, 52), (76, 52), (76, 68), (70.8, 68)]), 21.4, 23.0, 'frame', .35, 3), W(S(rr(71.8, 54, 75, 60, .4)), 22.8, 23.4, 'dark', .1), W(S(rr(71.8, 62, 75, 66, .4)), 22.8, 23.5, 'steel', .15)]
        q = S([(62.6, 111.6), (67.4, 116.4), (52.8, 131), (48, 126.2)]); half += [W(q, 21.4, 21.75, 'rubber', .1)]+stripes(inset(ccw(q), .5), 21.7, 21.95, 9)+[strut((s*72.4, 117.6), (s*55.8, 134.2), 2.4, 21.3, 22.2, 'frame', .2)]+[stud(s*y, z, 22.1, .7, .35) for y, z in ((70.8, 119.2), (57.4, 132.6))]
        # reveal: cable, clamps; outer edge straps
        half += [bevel(cyl('cable', (12.6, s*55.4, 0), Z, .8, 104, 14, 'rubber'), .1, 1)]+[H([(10.6, s*54), (14.6, s*54), (14.6, s*56.4), (10.6, s*56.4)][::s], z, z+2, 'frame', .15) for z in (6, 32, 58, 84, 100)]+[H([(5.4, s*55.2), (9, s*55.2), (9, s*56.4), (5.4, s*56.4)][::s], z0, z1, 'frame', .15) for z0, z1 in ((4, 48), (56, 100))]
        half += [W(S([(76.6, z), (80.7, z), (80.7, z+6), (76.6, z+6)]), 8, 18.6, 'frame', .25, 3) for z in (8, 60, 108)]
        # beam between corner and housing: collar and stiffeners
        half += [F([(4, 121), (22.6, 121), (24.4, 124), (24.4, 140), (17, 144.8), (4, 144.8)], *sorted((s*35.6, s*39)), 'frame', .3, 3)]+[F([(4, 121), (22.2, 121), (23.4, 124), (23.4, 139), (17, 144.5), (4, 144.5)], *sorted((s*y, s*(y+1.1))), 'paint', .15) for y in (28.2, 30.6, 33)]+[bolt((24.4, s*37.3, z), OX, .7, .4) for z in (126, 132, 138)]
    half.append(bevel(a, .35, 3, 22))
    # housing: screen at (25.5, 118.6)..(32.2, 129.2), lamp face at (30, 131.7)..(37.6, 135.3)
    half += [bevel(loft('box', [[(x, y, z) for x, z in ((4, 117.4), (24.2, 117.4), (24.9, 118.6), (31.6, 129.2), (30.6, 130.4), (29.5, 132.2), (37.0, 135.8), (36.6, 137.4), (30.6, 145.0), (20.2, 148), (4, 148))] for y in (-24.4, 24.4)], 'paint'), .3, 3, 25)]
    slant = lambda a, b, d0, d1: [(25.5+6.7*t+.845*d, 118.6+10.6*t-.533*d) for t, d in ((a, d0), (a, d1), (b, d1), (b, d0))]   # along the screen, d = in front of it
    half += [F(ccw(slant(-.1, 1.02, -.8, .5)), y0, y1, 'frame', .12) for y0, y1 in ((-23.8, -21.6), (21.6, 23.8))]+[F(ccw(slant(a, b, -.8, .45)), -21.8, 21.8, 'frame', .1) for a, b in ((-.12, .0), (1.0, 1.09))]
    half += [F(ccw([(29.4, 131.2), (30.6, 130.8), (38.6, 134.9), (38.4, 137), (31.4, 145.7), (29, 145.6)]), *y, 'frame', .2) for y in ((-25.4, -23.6), (23.6, 25.4))]+[F(ccw([(36.9, 135.3), (38.3, 135.4), (38.2, 136.9), (31, 145.6), (30.4, 144.9), (36.6, 137.2)]), -23.8, 23.8, 'steel', .1)]
    half += [bolt((12, y, 148), Z, .8, .45) for y in (-19, 0, 19)]+[F([(6, 147.6), (18, 147.6), (18, 149.0), (6, 149.0)], y, y+2.4, 'frame', .2) for y in (-13, -9, 6.6, 10.6)]
    return join('hazfrm', both_x(half))
def haz_lamps():
    out = []
    for s in (1, -1):
        U = [(.96, .004), (.97, .997), (.004, .997), (.005, .004)]; q = [(30*s, -23, 131.7), (37.6*s, -24, 135.3), (37.6*s, 24, 135.3), (30*s, 23, 131.7)]; g = [(25.5*s, -21.7*s, 118.6), (25.5*s, 21.7*s, 118.6), (32.2*s, 21.7*s, 129.2), (32.2*s, -21.7*s, 129.2)]
        out += [('textures/base_door/doorlamp2', *q[::s], U[::s]), ('textures/common/entitygui3' if s > 0 else 'textures/common/entitygui2', *g, ((0, 0), (1, 0), (1, 1), (0, 1)))]
        f = [(34.5*s, -15.6*s, 132.9), (34.5*s, 15.6*s, 132.9), (34.8*s, 15.6*s, 133.1), (34.8*s, -15.6*s, 133.1)]; out.append(('textures/sfx/flare_cv2' if s > 0 else 'textures/sfx/flare_cv', *f, ((0, 0), (1, 0), (1, 1), (0, 1))))
        for y0 in (-66, 63): a, b = (y0, y0+3) if s > 0 else (y0+3, y0); out.append(('textures/base_door/doorlight', (22.3*s, a, 51), (22.3*s, b, 51), (22.3*s, b, 69), (22.3*s, a, 69), ((1, 1), (1, 0), (0, 0), (0, 1))))
    return out
HAZ_FRM = [((-22, 56, 0), (-4, 80, 120)), ((4, 56, 0), (22, 80, 120)), ((-22, -80, 0), (-4, -56, 120)), ((4, -80, 0), (22, -56, 120)), ([(-41, 120), (41, 120), (56, 105), (80, 120), (56, 144), (-56, 144), (-80, 120), (-56, 105)], 4, 22), ([(-41, 120), (41, 120), (56, 105), (80, 120), (56, 144), (-56, 144), (-80, 120), (-56, 105)], -22, -4), ((-34, -24, 118), (34, 24, 148))]

# ---- tank that hangs from the ceiling: radius 40, z -320..0, hatches with valves on the side facing +y ----
def pipe_tank():
    body = [(0, -320), (10, -319.4), (17.6, -318), (24.4, -316), (29.8, -313.6), (34.2, -310.4), (37.5, -306), (39.4, -301), (40, -296), (40, 0)]; P = [turned(body, 'paint', 128)]
    for z, w in ((-296, 2.4), (-180, 3), (-92, 3), (-4, 3)): P += [bevel(turned([(39.4, z-w), (41.2, z-w), (41.2, z+w), (39.4, z+w)], 'frame', 128), .2, 2, 30)]+[bolt((41.2*math.cos(a), 41.2*math.sin(a), z), (math.cos(a), math.sin(a), 0), .8, .5) for a in round_(28, .1)]
    for a in round_(8, .2): P += [moved([H([(39.4, -2.2), (40.9, -2.2), (40.9, 2.2), (39.4, 2.2)], z0, z1, 'paint', .25) for z0, z1 in ((-177, -95), (-89, -7))], Matrix.Rotation(a, 4, 'Z'))]
    P += [disc((0, 0, -321.4), Z, 8, 2.6, 'frame', .4, 48)]+[bolt((6*math.cos(a), 6*math.sin(a), -321.2), (0, 0, -1), .8, .5) for a in round_(8)]
    # raised plate with two domed hatches
    q = rr(-18, -290, 18, -184, 13, 10); P += [bevel(loft('panel', [[(x, y, z) for x, z in (inset(q, k) if k else q)] for y, k in ((34, 0), (44.2, 0), (46, 1.6))], 'paint'), .4, 3, 25)]
    P += [bolt((x, 46, z), (0, 1, 0), .9, .55) for x in (-14.8, 14.8) for z in (-274, -255, -237, -219, -200)]
    for z in (-260, -212):
        P += [disc((0, 45.6, z), (0, 1, 0), 14.6, 2.6, 'frame', .5, 72), bevel(cyl('dome', (0, 48, z), (0, 1, 0), 12.4, 3.0, 72, 'paint', 8.6), .9, 5, 20), disc((0, 50.6, z), (0, 1, 0), 3.4, 2.6, 'steel', .3, 32)]+[bolt((13.3*math.cos(a), 48.2, z+13.3*math.sin(a)), (0, 1, 0), .75, .5) for a in round_(14)]
        w = cyl('wheel', (0, 53.0, z), (0, 1, 0), 6.6, 1.3, 56, 'accent'); cut(w, cyl('c', (0, 52, z), (0, 1, 0), 5.3, 4, 56, 'accent')); P += [bevel(w, .4, 4, 30), disc((0, 52.8, z), (0, 1, 0), 1.5, 1.9, 'steel', .25, 6)]+[bevel(cyl('spoke', (0, 53.6, z), (math.cos(a), 0, math.sin(a)), .55, 5.8, 10, 'accent'), .05, 1) for a in round_(5, .3)]
        # outlet to the riser at the side
        P += [H([(-26, 33), (-14, 33), (-14, 49), (-26, 49)], z-8, z+8, 'frame', .8, 4), tube('outlet', [(-20, 41, z), (-29, 41, z), (-36, 39.4, z), (-42, 34, z), (-45.6, 26, z), (-46.6, 17, z+1), (-46.6, 9, z+4), (-46.4, 3, z+10), (-46.4, -.6, z+18)], 3.8, 'steel', 1.6, 24)]
        P += [bevel(cyl('flange', (x, 41, z), (-1, 0, 0), 5.6, 1.6, 36, 'frame'), .25, 2) for x in (-26, -28)]+[bolt((-29.6, 41+4.7*math.cos(a), z+4.7*math.sin(a)), (-1, 0, 0), .5, .4) for a in round_(8)]
    P += [cyl('riser', (-46.4, -.6, -243), Z, 4.3, 243, 32, 'steel')]
    for z in (-242, -196, -124, -52, -4): P += [bevel(cyl('cuff', (-46.4, -.6, z-1.8), Z, 5.6, 3.6, 36, 'frame'), .3, 3)]
    for z in (-196, -124, -52): P += [H([(-47, -4.4), (-38, -6), (-38, 5), (-47, 3.4)], z-3, z+3, 'frame', .3, 3)]+[bolt((-51.8, -.6, z-1), (-1, 0, 0), .8, .6)]
    P += [bevel(cyl('drain', (22, 30, -300), Z, 2.2, 20, 20, 'steel'), .2, 2)]
    return join('pipetank', P)
TANK = [('column', [(40*math.cos(a), 40*math.sin(a)) for a in round_(12)], -320, 0), ('column', [(-18, 34), (18, 34), (18, 53), (-18, 53)], -288, -184), ('column', [(-51, -5), (-40, -5), (-26, 45), (-36, 45), (-51, 20)], -266, -204), ('column', [(-51, -5), (-40, -5), (-40, 4), (-51, 4)], -204, 0)]

# ---- security camera, looks along -y ----
def camera():
    q = [(-3.9, -1.2), (-3.5, -1.6), (3.5, -1.6), (3.9, -1.2), (3.9, 3.8), (2.5, 6.6), (-2.5, 6.6), (-3.9, 3.8)]; tall = [(x, z+(1.0 if z > 5 else .3 if z > 3 else 0)) for x, z in q]
    b = loft('body', [[(x, y, z) for x, z in r] for y, r in ((2.2, inset(q, .5)), (1.8, q), (-1.6, q), (-3.4, tall), (-6.6, tall), (-7.4, inset(tall, .6)))], 'paint')
    P = [bevel(b, .16, 3, 22)]
    for s in (-1, 1):
        P += [W([(-5.6, .2), (.8, .2), (.8, 2.9), (-5.6, 2.9)][::1], *sorted((s*3.8, s*4.02)), 'frame', .08, 2)]+[bolt((s*4.0, y, z), (s, 0, 0), .22, .12, 'steel', 'socket') for y in (-5.1, .3) for z in (.7, 2.4)]+[W(rr(-4.6+k*.62, 1.0, -4.25+k*.62, 2.2, .1, 2), *sorted((s*3.9, s*4.06)), 'dark', .02, 1) for k in range(5)]
        P += [bevel(cyl('screw', (s*2.6, 2.1, z), (0, 1, 0), .32, .22, 12, 'steel'), .04, 1) for z in (-.6, 4.4)]
    P += [H(rr(-1.6, -4.8, 1.6, -.6, .4), 6.4, 7.5, 'frame', .15), bevel(cyl('plug', (0, 2.0, 1.2), (0, 1, 0), 1.0, .9, 24, 'dark'), .1, 2), bevel(cyl('nut', (0, 2.0, 1.2), (0, 1, 0), 1.35, .4, 6, 'steel'), .06, 1)]
    lens = lambda r0, r1, a, b, m, n=48: cyl('lens', (0, a, 2.5), (0, -1, 0), r0, a-b, n, m, r1)
    P += [bevel(lens(3.5, 3.3, -7.0, -8.6, 'frame', 8), .16, 2), bevel(lens(3.0, 3.0, -8.5, -9.8, 'steel'), .1, 2)]+[bevel(lens(2.75, 2.75, -9.7-k*.42, -9.98-k*.42, 'dark'), .05, 1) for k in range(4)]+[lens(2.5, 2.5, -9.6, -11.5, 'dark')]
    hood = lens(2.6, 2.95, -11.3, -14.1, 'frame'); cut(hood, lens(1.7, 2.6, -12.4, -14.3, 'dark')); P += [bevel(hood, .08, 2, 30), lens(1.75, 1.75, -12.3, -12.5, 'dark')]
    glass = [(r, y) for r, y in ((1.62, -12.45), (1.5, -12.7), (1.2, -12.95), (.7, -13.1), (.01, -13.15))]; P.append(loft('glass', [[(r*math.cos(t), y, 2.5+r*math.sin(t)) for t in [2*math.pi*k/36 for k in range(36)]][::-1] for r, y in glass], 'screen'))
    P += [ring_y(2.95, 3.12, -13.5, -13.9, 'accent')]
    P += [bevel(loft('ledbox', [[(x, y, z) for x, z in ((-1.9, -2.3), (1.9, -2.3), (2.2, .2), (-2.2, .2))] for y in (-8.7, -7.0)], 'frame'), .12, 2)]
    return join('camera', P)
def ring_y(r0, r1, y0, y1, m): o = cyl('ring', (0, y0, 2.5), (0, -1, 0), r1, y0-y1, 48, m); cut(o, cyl('c', (0, y0+1, 2.5), (0, -1, 0), r0-.1, y0-y1+2, 48, m)); return o
def cam_led(): yield ('models/mapobjects/camera/camlight', (-1.7, -8.8, -2.1), (1.7, -8.8, -2.1), (1.7, -8.8, .3), (-1.7, -8.8, .3), ((0, 0), (1, 0), (1, 1), (0, 1)))
CAMERA = [((-3.9, -7, -1.6), (3.9, 2.2, 7)), ((-2.6, -14, -.1), (2.6, -7, 5.1))]
