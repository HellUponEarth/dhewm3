# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""The big microscope of Delta Labs (cscope: base, column, canopy and four moving arms) and the canister machine of Alpha Labs 2 (mfs)."""
from depot import *

def oval(d, y0, ry, f, n=20, c=9, notch=40, nf=None):
    """plan of base and canopy: half round at the back, two arms with cut corners in front; d = how far the wall leans in"""
    w = 66-d; back = [(w*math.cos(a), y0+(ry-d)*math.sin(a)) for a in np.linspace(0, math.pi, 2*n+1)]
    q = [(notch, f+d), (w-c-6, f+d), (w-c, f+d+1), (w-1.2, f+d+c+4), (w, f+d+c+9)]
    if nf is None: return q+back+[(-x, y) for x, y in q[::-1]]
    return q+back+[(-x, y) for x, y in q[::-1]]+[(-notch, nf-3), (-notch+3, nf), (notch-3, nf), (notch, nf-3)]
def around(y0, ry, d, a, z, objs):
    """parts modelled facing +x at the origin, set on the round back at the angle a"""
    c, s = math.cos(a), math.sin(a); n = Vector((c*(ry-d), s*(66-d), 0)).normalized(); return moved(flat(objs), Matrix.Translation(((66-d)*c, y0+(ry-d)*s, z)) @ Matrix.Rotation(math.atan2(n.y, n.x), 4, 'Z'))

def scope_base():
    R = lambda d, z: [(x, y, z) for x, y in oval(d, 0, 66, -88.7, nf=-66.5)]; L = lambda rows, m, e: bevel(loft('b', [R(d, z) for d, z in rows], m), e, 2, 25)
    lo = L([(.6, 0), (.6, 27.6)], 'paint', .8); up = L([(.4, 38), (3.6, 42.4), (9.6, 63.2), (11, 64.4)], 'paint', .8)
    cut(up, lathe([(.01, 54.6), (34.5, 54.6), (45.4, 60.6), (49, 65), (49, 70), (.01, 70)], (0, 0, 0), Z, 'dark', 0, 96)); P = [lo, up, L([(-1, 1.2), (-1, 4)], 'dark', .5), L([(3.4, 26), (3.4, 39)], 'dark', .3), L([(-1.6, 29.2), (-1.6, 32), (-.6, 33.4)], 'frame', .5), L([(-.6, 35.6), (-.2, 37.4)], 'frame', .4)]
    P += [lathe([(49, 63.6), (52, 63.6), (52, 65.4), (49.6, 65.4)], (0, 0, 0), Z, 'steel', .4, 128), lathe([(.01, 54), (34, 54), (34, 55.4), (30, 55.4), (30, 54.9), (.01, 54.9)], (0, 0, 0), Z, 'dark', .2, 96), lathe([(12, 54.6), (27, 54.6), (27, 56), (25.6, 56.8), (13.4, 56.8), (12, 56)], (0, 0, 0), Z, 'frame', .4, 96), lathe([(.01, 54.6), (8, 54.6), (8, 56.6), (6, 57.6), (.01, 57.6)], (0, 0, 0), Z, 'steel', .3, 64), lathe([(8.6, 54.6), (11.2, 54.6), (11.2, 55.8), (8.6, 55.8)], (0, 0, 0), Z, 'lamp', .2, 64)]
    P += polar_at([bolt((28.6, 0, 55.2), Z, .8, .5), bolt((50.6, 0, 65.4), Z, .6, .3, 'steel', 'socket')], (0, 0, 0), range(0, 360, 30))+polar_at([B(35, -.8, 54.8, 44, .8, 62, 'frame', .3)], (0, 0, 0), range(15, 375, 30))
    bay = lambda k: [W(rr(-7, -8.6, 7, 8.6, 1.4), -1, .9, 'frame', .35)]+([W(rr(-5.4, -7, 5.4, 7, .8), .4, 1.3, 'dark', .2)]+[W(rr(-4.4, z, 4.4, z+1.2, .5), 1, 1.9, 'frame', .2) for z in (-5.4, -3, -.6, 1.8, 4.2)] if k else [W(rr(-5.6, -7.2, 5.6, 7.2, .8), .5, 1.6, 'paint', .3), W(rr(-2.6, 1, 2.6, 4.4, .5), 1.3, 2.1, 'dark', .2)])+[bolt((1, y, z), OX, .5, .3, 'steel', 'socket') for y in (-6.2, 6.2) for z in (-7.8, 7.8)]
    for i, a in enumerate(np.radians((18, 50, 90, 130, 162))): P += around(0, 66, .8, a, 15.4, bay(i % 2))
    for a in np.radians((34, 146)): P += around(0, 66, .6, a, 36, [W(rr(-7.6, -12.6, 7.6, 12.6, 3), -6, 1.6, 'frame', .6), W(rr(-5.4, -10, 5.4, 10, 2), 1, 2.6, 'dark', .4), disc((2, 0, 4), OX, 3.4, 1.5, 'steel', .4, 32), disc((2, 0, -5), OX, 2.4, 1.4, 'steel', .3, 6), *screws([(1.6, y, z) for y in (-6.4, 6.4) for z in (-8, 8)], OX, .7, .4)])
    P += around(0, 66, 1, math.pi/2, 47, [W(rr(-11, -4.4, 11, 4.4, 1.6), -7, 0, 'frame', .5), W(rr(-9, -2.6, 9, 2.6, .8), -.4, .7, 'dark', .3)]+[disc((.4, y, 0), OX, 1, .8, 'lamp', .2, 20) for y in (-6, -2, 2, 6)])
    tilt = math.atan2(6, 21)   # the leaning wall between flange and top
    for i, a in enumerate(np.radians((8, 62, 118, 172))): P += around(0, 66, 6.6, a, 53, moved([W(rr(-8, -5.6, 8, 5.6, 1), -.6, .9, 'frame' if i % 3 else 'dark', .3), *[W(rr(-6.4, z, 6.4, z+1.2, .5), .4, 1.5, 'dark' if i % 3 else 'frame', .2) for z in (-3.6, -.6, 2.4)]], Matrix.Rotation(-tilt, 4, 'Y')))
    for s in (-1, 1):   # arms: panels outside, inside and in front
        P += [q for y in (-46, -22) for q in moved(bay(y > -30), Matrix.Translation((s*65.4, y, 15)) @ Matrix.Rotation(0 if s > 0 else math.pi, 4, 'Z'))]+moved([W(rr(-3.6, -8.6, 3.6, 8.6, 1), -.6, .9, 'frame', .3), W(rr(-2.4, -7, 2.4, 7, .6), .4, 1.3, 'dark', .2), W(rr(-1, -3, 1, 3, .4), 1, 1.9, 'lamp', .2)], Matrix.Translation((s*46.4, -88, 15)) @ Matrix.Rotation(-math.pi/2, 4, 'Z'))
        P += [W(rr(-85, 6, -69, 24, 1.6), *sorted((s*39.2, s*40.6)), 'frame', .4), H(rr(s*51-6.4, -72, s*51+6.4, -24, 2), 64, 65.4, 'frame', .4)]+[H(rr(s*51-4.6, y, s*51+4.6, y+1.6, .6), 65.2, 65.9, 'dark', .25) for y in range(-68, -27, 5)]+[bolt((s*51+k*5.4, y, 65.3), Z, .6, .35, 'steel', 'socket') for k in (-1, 1) for y in (-70, -26)]
    P += [F(rr(-36, 6, 36, 24, 2), -67.6, -66, 'frame', .4)]+[F(rr(x-9, 8.4, x+9, 21.6, 1), -68.3, -67, 'dark', .3) for x in (-23, 0, 23)]+[F(rr(x-7.6, z, x+7.6, z+1.3, .5), -68.9, -67.8, 'frame', .2) for x in (-23, 23) for z in (10, 13, 16, 19)]
    return join('scopebase', flat(P))
SBASE = [('column', [(66*math.cos(a), 66*math.sin(a)) for a in np.linspace(0, math.pi, 9)], 0, 64), ((-66, -66.5, 0), (66, 0, 64)), ((40, -88.7, 0), (64, -66.5, 64)), ((-64, -88.7, 0), (-40, -66.5, 64))]

def web(w, inner):
    o = W(ccw([(12, -6), (12, 144)]+[(p.y, p.z) for p in inner[::-1] if p.y < 6]+[(-12, -6)]), -w, w, 'paint', 0); cut(o, F([(-w, 160)]+[(w*math.cos(a), 34+w*.985*math.sin(a)) for a in np.linspace(math.pi, 2*math.pi, 33)]+[(w, 160)], -200, 100, 'paint', 0), op='INTERSECT'); return bevel(o, .8, 3, 40)
def scope_back():
    """swan neck: a shell with a round back swept along the bend, a flat sided web in front of it, and the head on top"""
    c = smooth([(0, 10, -4.8), (0, -12.7, -4.4), (0, -45, 2.6), (0, -80, 23), (0, -110, 57), (0, -126, 91), (0, -131.4, 127), (0, -131.6, 146)], 42); T = [((c[min(i+1, len(c)-1)]-c[max(i-1, 0)]).normalized()) for i in range(len(c))]
    D, w, arcs = 34, 39.4, np.linspace(0, math.pi, 25); rings = []; inner = []
    for p, t in zip(c, T):
        n = Vector((0, t.z, -t.y))   # towards the inside of the bend
        rings.append([tuple(Vector((w*math.cos(a), 0, 0))+p+n*(D*(1-math.sin(a)**.8))) for a in arcs]); inner.append(p+n*D)
    P = [bevel(loft('neck', rings, 'paint'), .5, 2, 50), web(w, inner)]
    stad = lambda d: [((39.7-d)*math.cos(a), -99.5+(32.3-d)*math.sin(a)) for a in np.linspace(math.pi, 2*math.pi, 25)]+[((39.7-d)*math.cos(a), -54+(31.5-d)*math.sin(a)) for a in np.linspace(0, math.pi, 25)]
    S = lambda rows, m, e: bevel(loft('head', [[(x, y, z) for x, y in stad(d)] for z, d in rows], m), e, 3, 30)
    P += [S([(146, 0), (188, 0)], 'paint', .8), S([(144.4, -.9), (150, -.9)], 'frame', .6), S([(187, 1.4), (207, 1.4)], 'dark', .3), S([(190, -.4), (192, -.4)], 'frame', .4), S([(202, -.4), (204.4, -.4)], 'frame', .4), S([(206, 0), (219, 0), (223, 3.4)], 'paint', .8), S([(222.4, 9), (224.4, 10)], 'frame', .4)]
    for i, (p, t) in enumerate(zip(c, T)):   # ribs round the neck
        if i % 6 == 3 and 5 < i < len(c)-3:
            n = Vector((0, t.z, -t.y)); P.append(loft('rib', [[tuple(p+t*k+n*(D*(1-math.sin(a)**.8)-(1.5*math.sin(a)))+Vector(((w+1.5)*math.cos(a), 0, 0))) for a in arcs] for k in (-1.6, 1.6)], 'frame'))
    # big motor cover at the front
    c0 = (0, 0, 103.8); P += [lathe([(.01, 10), (41, 10), (41, 13.6), (39.6, 15), (.01, 15)], c0, Y, 'frame', .5, 96), lathe([(30, 14), (38, 14), (36.4, 17), (31.4, 20.8), (30, 20.8)], c0, Y, 'dark', .4, 96), lathe([(.01, 14), (29.4, 14), (29.4, 18), (28, 19.6), (.01, 19.6)], c0, Y, 'frame', .4, 96), lathe([(.01, 19), (9, 19), (9, 21.6), (8, 22.4), (.01, 22.4)], c0, Y, 'steel', .4, 48), lathe([(20, 19), (23, 19), (23, 20.6), (20, 20.6)], c0, Y, 'steel', .3, 96)]
    for a in round_(12): P += [bolt((25.8*math.cos(a), 19.6, 103.8+25.8*math.sin(a)), Y, 1, .6), moved([B(11, 19, -1.1, 18.6, 21, 1.1, 'dark', .3)], Matrix.Translation(c0) @ Matrix.Rotation(a, 4, 'Y'))]
    P += [F(ccw([(-41, 30), (-39, 18), (-30, 6.6), (-16, -.6), (0, -3), (16, -.6), (30, 6.6), (39, 18), (41, 30), (41, 58), (32, 62), (-32, 62), (-41, 58)]), 10.6, 14.6, 'paint', .7), F(rr(-24, 22, 24, 50, 3), 14, 15.8, 'frame', .4)]+[F(rr(-20, z, 20, z+2.4, 1), 15.4, 16.6, 'dark', .3) for z in (26, 31, 36, 41, 45.6)]+[bolt((x, 14.6, z), Y, .9, .5) for x in (-34, 34) for z in (22, 54)]
    side = []   # x = away from the wall, seen from the +x side
    G = lambda a0, a1, r0, r1: ccw([(-22+r*math.cos(a), 104+r*math.sin(a)) for r, aa in ((r1, np.linspace(a0, a1, 15)), (r0, np.linspace(a1, a0, 15))) for a in aa]); rad = math.radians
    side += [W(G(rad(184), rad(276), 18, 70), 38.8, 40.6, 'frame', .4), W(G(rad(188), rad(272), 23, 65), 40, 41.2, 'dark', .3)]+[W(G(rad(191+k*13.6), rad(199+k*13.6), 30, 58), 40.8, 42.6, 'frame', .4) for k in range(6)]+[disc((39, -22, 104), OX, 14.6, 2.4, 'frame', .5, 64), disc((41, -22, 104), OX, 12, 1.5, 'steel', .4, 64), disc((42, -22, 104), OX, 8, 1.6, 'dark', .4, 48), disc((43, -22, 104), OX, 3.4, 1.2, 'steel', .3, 6)]
    side += [W(rr(-86, 128, 4, 137, 2), 38.8, 40.6, 'frame', .4)]+[W(rr(y, 130, y+7, 135, .8), 40.2, 41.4, 'dark', .3) for y in range(-80, 0, 11)]+[W(rr(-3, 24, 7, 84, 1.6), 38.8, 40.4, 'frame', .4)]+[bolt((40.2, 2, z), OX, .8, .5) for z in (28, 40, 54, 68, 80)]+[bolt((39.4, *q), OX, .8, .5) for q in ((-60, 121), (-88, 121), (-96, 108), (-92, 70), (-66, 38), (-30, 20))]
    P += both_x(side)+[q for y in (-94, -77, -60) for q in both_x([W(rr(y-6, 158, y+6, 178, 1.4), 38.6, 40.8, 'frame', .4), W(rr(y-4.4, 160, y+4.4, 176, .8), 40.2, 41.4, 'dark', .25)])]
    return join('scopeback', flat(P))
SBACK = [((-40, -100, 100), (40, 12, 145)), ((-40, -126, 125), (40, -26, 223)), ((-40, -60, 20), (40, 14, 100)), ((-40, -108, 62), (40, -60, 100)), ((-39, -39, 104-34), (39, 20, 104+34)), ((-30, -40, 0), (30, 14, 20))]

def scope_canopy():
    R = lambda d, z: [(x, y, z) for x, y in oval(d, 48, 70, -118.4, nf=-40.1)]; L = lambda rows, m, e: bevel(loft('b', [R(d, z) for d, z in rows], m), e, 2, 25)
    P = [L([(.6, -5), (.6, 39), (2.4, 41)], 'paint', .8), L([(10.2, -38.6), (7.4, -34), (1.6, -11)], 'paint', .8), L([(4, -12), (4, -4)], 'dark', .3), L([(-.4, -10), (-.4, -7.6)], 'frame', .4), L([(-.6, 18), (-.6, 21)], 'frame', .4), L([(1.4, 17), (1.4, 22)], 'dark', .3)]
    pan = lambda k: [W(rr(-8, -5.4, 8, 5.4, 1.4), -.8, .9, 'frame', .35)]+([W(rr(-6.4, z, 6.4, z+1.3, .5), .4, 1.6, 'dark', .2) for z in (-3.8, -.6, 2.6)] if k else [W(rr(-6, -3.6, 6, 3.6, .8), .4, 1.5, 'paint', .3), disc((1, 0, 0), OX, 2, 1, 'dark', .2, 6)])+[bolt((.9, y, z), OX, .5, .3, 'steel', 'socket') for y in (-6.8, 6.8) for z in (-4.4, 4.4)]
    for i, a in enumerate(np.radians((14, 45, 76, 104, 135, 166))): P += around(48, 70, .8, a, 6, pan(i % 2))+around(48, 70, .8, a, 30, [W(rr(-9, -5, 9, 5, 1), -.6, .8, 'paint', .35)]+screws([(.8, y, z) for y in (-7.6, 7.6) for z in (-3.6, 3.6)], OX, .5, .3))
    for s in (-1, 1):
        t = lambda y, z: Matrix.Translation((s*65.4, y, z)) @ Matrix.Rotation(0 if s > 0 else math.pi, 4, 'Z')
        P += [q for i, y in enumerate((-78, -44, -10, 24)) for q in moved(pan(i % 2), t(y, 6))]+moved([disc((-1, 0, 0), OX, 13, 2.4, 'frame', .5, 64), disc((1, 0, 0), OX, 10.6, 1.2, 'dark', .4, 64), disc((1.6, 0, 0), OX, 6, 1.6, 'steel', .4, 48)]+[bolt((1.4, 11.8*math.cos(a), 11.8*math.sin(a)), OX, .6, .35, 'steel', 'socket') for a in round_(8)], t(-62, 31-1.4) @ Matrix.Scale(.68, 4))
        P += [F(rr(s*52-7, -2, s*52+7, 14, 1.4), -119.4, -117.6, 'frame', .4), F(rr(s*52-5, 0, s*52+5, 12, .8), -120, -118.6, 'dark', .3), F(rr(s*52-5, 25, s*52+5, 36, 1), -119, -117.6, 'frame', .3), H(rr(s*52-7, -108, s*52+7, -48, 2.4), 40.4, 42.2, 'frame', .5)]+[H(rr(s*52-5, y, s*52+5, y+2, .8), 41.8, 42.7, 'dark', .3) for y in range(-104, -52, 7)]
        P += [H(rr(s*50-3.4, -98, s*50+3.4, -44, 1.6), -40, -38, 'frame', .4), H(rr(s*50-2.2, -95, s*50+2.2, -47, 1), -40.5, -39.4, 'lamp', .25)]
    P += [H(rr(-40, -24, 40, 84, 10), 40.4, 42, 'frame', .5), H(rr(-34, -18, 34, 78, 8), 41.6, 42.8, 'paint', .4)]+[H(rr(x-12, y, x+12, y+2.4, 1), 42.6, 43.5, 'dark', .3) for x in (-18, 18) for y in range(4, 60, 7)]+[bolt((x, y, 42), Z, 1, .6) for x in (-37, 37) for y in (-14, 14, 46, 74)]
    P += [H(rr(-30, -20, 30, 78, 12), -40.4, -38, 'frame', .5), lathe([(12, -41.6), (24, -41.6), (25, -40.6), (25, -39.4), (12, -39.4)], (0, 30, 0), Z, 'dark', .4, 96), lathe([(.01, -42.6), (9, -42), (11, -40), (.01, -40)], (0, 30, 0), Z, 'lamp', .3, 64)]+[bolt((22*math.cos(a), 30+22*math.sin(a), -41.6), (0, 0, -1), .8, .5) for a in round_(12)]+[F(rr(-34, -30, 34, 32, 3), -41, -39.4, 'frame', .4)]+[F(rr(x-9, -24, x+9, 26, 1.4), -41.8, -40.4, 'dark', .3) for x in (-22, 0, 22)]
    return join('canopy', flat(P))
SCANOPY = [('column', [(66*math.cos(a), 48+70*math.sin(a)) for a in np.linspace(0, math.pi, 9)], -34, 41), ((-66, -40, -34), (66, 48, 41)), ((40, -118, -34), (64, -40, 41)), ((-64, -118, -34), (-40, -40, 41))]

def scope_shoulder():
    """hangs or stands between pivot and arm: a drum below, two cheeks and the axle at the origin"""
    P = [lathe([(.01, -30), (13, -30), (13.6, -29), (13.6, 29), (13, 30), (.01, 30)], (0, 0, -60.6), Y, 'paint', .4, 64)]+[lathe([(12, a), (14.2, a), (14.2, a+3), (12, a+3)], (0, 0, -60.6), Y, 'frame', .4, 64) for a in (-30.6, -18, -1.5, 15, 27.6)]
    e = [lathe([(.01, 29), (12.8, 29), (10.9, 36), (10.9, 38.6), (9.8, 39.9), (.01, 39.9)], (0, 0, -60.6), Y, 'dark', .4, 64), lathe([(5, 39), (8, 39), (8, 40.6), (5, 40.6)], (0, 0, -60.6), Y, 'steel', .3, 48), B(-3.6, 39, -61.4, 3.6, 40.2, -59.8, 'steel', .2)]
    e += [F(ccw([(-7, -56), (7, -56), (7, 4), (4, 8.2), (-4, 8.2), (-7, 4)]), 19.2, 30, 'paint', .8), F(rr(-8, -50, 8, -44, 1), 18.6, 30.6, 'frame', .5), F(rr(-4, -38, 4, -14, 3), 29.4, 31, 'frame', .4), F(rr(-2.6, -36, 2.6, -16, 2), 30.6, 31.6, 'dark', .3), disc((0, 29, .4), Y, 6, 2, 'frame', .4, 48), disc((0, 30.6, .4), Y, 3.6, 1.2, 'steel', .3, 6)]+[W(rr(20.6, -40, 28.6, -6, 1), *sorted((s*6.6, s*7.7)), 'frame', .3) for s in (-1, 1)]+[W(rr(22, z, 27.2, z+1.6, .6), *sorted((s*7.4, s*8.3)), 'dark', .25) for s in (-1, 1) for z in (-36, -31, -26, -21, -16)]+[bolt((x, 30, z), Y, .7, .4) for x in (-5.4, 5.4) for z in (-41.4, -8)]
    P += both_yq(e)+[lathe([(.01, -20), (5.2, -20), (5.2, 20), (.01, 20)], (0, 0, .4), Y, 'steel', .3, 48), W(rr(-19.6, -50, 19.6, -27.4, 1), -6.4, 6.4, 'paint', .8)]+[lathe([(5, y), (6.3, y), (6.3, y+2.4), (5, y+2.4)], (0, 0, .4), Y, 'dark', .3, 48) for y in (-19, -7, 4.6, 16.6)]
    for s in (-1, 1): P += [W(rr(-15.4, -46.6, 15.4, -30.6, 1.4), *sorted((s*6, s*7.2)), 'frame', .35), W(ccw([(-7, -45), (7, -45), (0, -32.6)]), *sorted((s*7, s*8)), 'accent', .3), W(ccw([(-4.4, -43.4), (4.4, -43.4), (0, -35.6)]), *sorted((s*7.6, s*8.4)), 'dark', .2)]+[bolt((s*7.2, y, z), (s, 0, 0), .7, .4) for y in (-13.4, 13.4) for z in (-44.4, -32.8)]+[W(rr(y-3.6, -65, y+3.6, -56, 1), *sorted((s*12.6, s*14.4)), 'dark', .3) for y in (-9.4, 9.4)]
    return join('shoulder', flat(P))
def dup(objs):
    out = []
    for o in flat(objs): c = o.copy(); c.data = o.data.copy(); bpy.context.collection.objects.link(c); out.append(c)
    return out
def both_yq(objs): return flat(objs)+moved(dup(objs), Matrix.Rotation(math.pi, 4, 'Z'))
SSHOULDER = [((-13.8, -39.9, -74), (13.8, 39.9, -47)), ((-7, -30, -47), (7, -19, 8)), ((-7, 19, -47), (7, 30, 8)), ((-7, -19, -50), (7, 19, -27)), ((-5, -19, -5), (5, 19, 6))]

def scope_arm():
    P = [F(ccw([(-12.4, -6.4), (5.4, -6.4), (8.9, -4.6), (8.9, 4.8), (5.4, 6.6), (-12.4, 6.6)]), -9.7, 9.7, 'paint', .7), F(ccw([(-38, -3.6), (-20.6, -3.6), (-12, -6), (-12, 6), (-20.6, 2.6), (-38, 2.6)]), -4.8, 4.8, 'frame', .6), F(ccw([(-54, -3.6), (-37.6, -3.6), (-37.6, 2.6), (-50, 2.6)]), -9.9, 9.9, 'frame', .6)]
    for s in (-1, 1):
        y = lambda a, b: sorted((s*a, s*b)); P += [F(ccw([(-49.8, 2.4), (-54.8, -3.4), (-65.2, 6.9), (-66.2, 9.3), (-62.1, 13.4), (-59.6, 12.4)]), *y(5.1, 10), 'paint', .5), F(ccw([(-53, 1.4), (-55, -.6), (-62.4, 7), (-60.6, 9)]), *y(9.6, 10.7), 'dark', .25), disc((0, *[s*9.4], 0), (0, s, 0), 4.6, 1.4, 'frame', .35, 48), disc((0, s*10.4, 0), (0, s, 0), 2.6, 1, 'steel', .25, 6), F(rr(-34, -2, -22, 1.2, .8), *y(4.4, 5.4), 'dark', .25), disc((-62, s*4.4 if s > 0 else -5.6, 9.6), Y, 1.8, 1.2, 'steel', .25, 24)]+[bolt((x, s*9.7, z), (0, s, 0), .6, .35, 'steel', 'socket') for x in (-10, 6) for z in (-4, 4)]+[F(rr(-46.4, -2.4, -40, 1.4, .6), *y(9.6, 10.4), 'dark', .25)]
    P += [H(rr(-9.4, -6.6, 2.6, 6.6, 1), 6.2, 7.4, 'frame', .3), H(rr(-7.6, -4.6, .8, 4.6, .6), 7.2, 7.9, 'lamp', .2), tube('hose', [(-11, 0, 5.4), (-16, 0, 6.6), (-26, 0, 4.2), (-36, 0, 4), (-45, 0, 2.4)], 1, 'rubber', 1.2, 18, .14, .8), W(rr(-6, -3.4, 6, 3.4, 1), 8.6, 9.7, 'dark', .3)]+[B(x, -5.4, -4.2, x+1.4, 5.4, 3.2, 'steel', .3) for x in (-24, -31)]
    return join('scopearm', flat(P))
SARM = [((-12.6, -9.8, -6.6), (8.9, 9.8, 6.6)), ((-54.8, -10, -3.6), (-37.6, 10, 2.6)), ((-37.9, -4.8, -3.6), (-12.6, 4.8, 3)), ((-66, -10, 0), (-52, 10, 12))]

def scope_pivot():
    P = [lathe([(.01, -18.4), (15.6, -18.4), (17.8, -16.4), (17.8, 1), (17.8, 20), (16.6, 21.4), (.01, 21.4)], (0, 0, 0), Z, 'paint', .4, 96)]+[lathe([(17, a), (18.6, a), (18.6, b), (17, b)], (0, 0, 0), Z, m, .35, 96) for a, b, m in ((3, 11.4, 'dark'), (-15.6, -13.6, 'frame'), (1.4, 3, 'frame'), (11.4, 13, 'frame'))]
    P += polar_at([W(rr(-2.6, 4.4, 2.6, 10, .7), 18, 19.2, 'frame', .25)], (0, 0, 0), range(0, 360, 30))+polar_at([W(rr(-4.4, -11.4, 4.4, -1, 1), 17, 18.6, 'frame', .35), W(rr(-3, -9.6, 3, -2.8, .6), 18.2, 19.1, 'dark', .2)], (0, 0, 0), range(0, 360, 60))+polar_at([bolt((17.8, 0, -6), OX, .8, .5), bolt((17.8, 0, 16.6), OX, .6, .35, 'steel', 'socket')], (0, 0, 0), range(30, 390, 60))+polar_at([bolt((13, 0, 21.4), Z, .8, .5), bolt((12.6, 0, -18.4), (0, 0, -1), .8, .5)], (0, 0, 0), range(0, 360, 45))
    P += [lathe([(5, 21), (9, 21), (9, 22.6), (5, 22.6)], (0, 0, 0), Z, 'steel', .3, 64), lathe([(5, -19.8), (9, -19.8), (9, -18), (5, -18)], (0, 0, 0), Z, 'steel', .3, 64)]
    return join('pivot', flat(P))
SPIVOT = [('column', [(18.2*math.cos(a), 18.2*math.sin(a)) for a in round_(12)], -18.4, 21.4)]

def hexa(r, x0, x1, m, e, a=0): return W([(r*math.cos(t+a), r*math.sin(t+a)) for t in round_(6)], x0, x1, m, e)
def scope_hand3():
    """three hexagonal detector heads that look at the sample along -x"""
    def head():   # disc along x, its working face towards -x
        return [hexa(17.7, -2.9, 2.6, 'frame', .6), hexa(15, -3.8, -2, 'dark', .4), hexa(11.6, -4.4, -3, 'paint', .4), disc((-5, 0, 0), OX, 6.4, 1.4, 'steel', .3, 48), disc((-5.4, 0, 0), OX, 4.2, 1, 'screen', .1, 40), hexa(12, 2, 4, 'frame', .5), hexa(8, 3.4, 6, 'paint', .5)]+[bolt((-3.6, 13.6*math.cos(a), 13.6*math.sin(a)), (-1, 0, 0), .7, .4, 'steel', 'socket') for a in round_(6)]
    def frame(c, n, u): n, u = Vector(n).normalized(), Vector(u).normalized(); v = n.cross(u); return Matrix.Translation(c) @ Matrix(((n.x, u.x, v.x, 0), (n.y, u.y, v.y, 0), (n.z, u.z, v.z, 0), (0, 0, 0, 1)))
    P = moved(head(), frame((-24.3, 0, 20.6), (.866, 0, .5), (0, 1, 0)))
    for s in (-1, 1): P += moved(head(), frame((-24.2, s*18.5, -13), (.866, s*.5, 0), (-.5, s*.866, 0)))
    P += [F(ccw([(-4.4, -10), (5, -10), (5, 15.4), (-12.4, 27.5), (-23, 25.6), (-19.4, 18.2), (-16.8, 18.2), (-4.4, 11.4)]), -4.7, 4.7, 'paint', .6), B(-5.4, -15.4, -19.6, 5, 15.4, -10.1, 'frame', .6)]
    for s in (-1, 1): P += [H(ccw([(5, s*15), (-4.6, s*25), (-22, s*24.4), (-19.4, s*15.6), (-6, s*15)]), -19.4, -10.3, 'paint', .6), H(ccw([(1.6, s*16.4), (-4.8, s*22.8), (-15, s*22.8), (-14, s*18)]), -10.6, -9.4, 'dark', .3), F(rr(-3, -8, 3.4, 9, 1), *sorted((s*4.4, s*5.4)), 'dark', .3), disc((0, s*4.4 if s > 0 else -6.2, 12.4), Y, 3, 1.8, 'steel', .3, 32), B(-4, min(s*7, s*13), -10.4, 3.6, max(s*7, s*13), -8.8, 'dark', .3)]
    P += [disc((4.6, 0, -14.8), OX, 4.2, 1.6, 'steel', .3, 40), W(rr(-13.6, -18, -6, -11.6, .8), 4.6, 5.8, 'dark', .3), W(rr(6, -18, 13.6, -11.6, .8), 4.6, 5.8, 'dark', .3), W(rr(-3, -7, 3, 12, 1), 4.6, 5.9, 'frame', .35), tube('cable', [(5, 2.4, -8), (8, 2.4, 0), (8, 2, 12), (0, 1.6, 24), (-12, 1.4, 29.6), (-20, 1, 27.6)], .7, 'rubber', 1.2, 18)]
    return join('hand3', flat(P))
SHAND3 = [((-35, -18, 5), (-12, 18, 35)), ((-35, -34, -28), (-12, -2, 2.5)), ((-35, 2, -28), (-12, 34, 2.5)), ((-6, -25, -19.6), (5, 25, 15))]

def scope_hand4():
    """four hexagonal canisters in a hexagonal frame"""
    out = lambda k: [(35*k, -8.7*k), (35*k, 8.7*k), (20*k, 34.6*k), (-20*k, 34.6*k), (-35*k, 8.7*k), (-35*k, -8.7*k), (-20*k, -34.6*k), (20*k, -34.6*k)]
    f = W(ccw(out(1)), -17.6, -5.2, 'frame', 0); cut(f, W(ccw(out(.8)), -30, 10, 'dark', 0)); P = [bevel(f, .6, 3, 25)]
    can = [hexa(9.9, -22.4, 7.8, 'paint', .6), hexa(10.5, -19.6, -16.6, 'frame', .4), hexa(10.5, -5.6, -3, 'frame', .4), hexa(10.3, 1, 3.6, 'accent', .3), hexa(7.8, 7.2, 9, 'dark', .4), hexa(4.4, 8.6, 9.8, 'steel', .3), hexa(7.6, -23.6, -21.8, 'dark', .4), disc((-24.4, 0, 0), OX, 5, 1.4, 'steel', .3, 40), disc((-24.8, 0, 0), OX, 3.4, .8, 'screen', .1, 32)]
    for i, (y, z) in enumerate(((30, 0), (0, 26), (-30, 0), (0, -26))): P += moved(can if i == 3 else dup(can), Matrix.Translation((0, y, z)))
    P += [B(-17.6, -23.6, -6.4, -5.2, 23.6, 6.4, 'frame', .6)]
    for y in (-14, 0, 14): P += [F(ccw([(-5.6, -6.4), (13, -6.4), (13, 1.8), (-5.6, 6.4)]), y-3.2 if y else -4.8, y+3.2 if y else 4.8, 'paint' if not y else 'dark', .5), disc((12.4, y, -2.3), OX, 2.2, 1.6, 'steel', .3, 28)]
    for s in (-1, 1): P += [bolt((-5.2, s*24.6, s2*22.4), OX, 1, .6) for s2 in (-1, 1)]+[W(ccw([(s*30, t*14), (s*23, t*26), (s*21, t*25), (s*28, t*13)]), -5.6, -4.2, 'dark', .25) for t in (-1, 1)]+[tube('cable', [(-1, s*6, 5), (2, s*10, 10), (0, s*9, 18), (-3, s*6, 24)], .7, 'rubber', 1.2, 14)]
    P += [disc((-19.6, 0, 0), OX, 5.4, 2.2, 'steel', .4, 40), W(rr(-15, -3.4, -7, 3.4, .8), -18.6, -17.2, 'dark', .3), W(rr(7, -3.4, 15, 3.4, .8), -18.6, -17.2, 'dark', .3)]
    return join('hand4', flat(P))
SHAND4 = [((-22.5, -40, -8.7), (8, 40, 8.7)), ((-22.5, -10, -34.7), (8, 10, 34.7)), ((-17.8, -27, -20), (-5, 27, 20))]

# --- canister machine -----------------------------------------------------------------------------------------------------------
C0 = (0, 0, 56.1)
def ringy(r0, r1, y0, y1, m, e=.4, c=C0, n=96): return lathe([(r0, y0), (r1, y0), (r1, y1), (r0, y1)], c, Y, m, e, n)
def mfs_main():
    """barrel that swallows the canister from the front (-y); four clamps behind it hold the wheel"""
    P = [lathe([(17.4, -100.4), (20.6, -100.4), (28.4, -96), (28.4, -90), (17.4, -90)], C0, Y, 'frame', .5, 96), lathe([(17.4, -94), (28, -92), (39.7, -83.4), (48.6, -71.6), (54.2, -58), (55.6, -47), (17.4, -47)], C0, Y, 'paint', .3, 128), lathe([(.01, -48), (56, -48), (56, -19.9), (53, -15), (53, -2), (.01, -2)], C0, Y, 'paint', .6, 128), lathe([(.01, -49.4), (17.6, -49.4), (17.6, -48), (.01, -48)], C0, Y, 'dark', .1, 64), lathe([(.01, -3), (50, -3), (50, -1), (46, -.4), (.01, -.4)], C0, Y, 'dark', .4, 96)]
    P += [ringy(17, 19.4, -101.2, -99.4, 'steel', .3), ringy(27, 29.4, -92.6, -90.6, 'steel', .3)]+[ringy(16.9, 17.8, y, y+2, 'frame', .2) for y in range(-94, -50, 8)]+[ringy(55, 57, y, y+2.2, 'frame', .4) for y in (-47, -22.6)]+[ringy(54, 55.6, -15.6, -12, 'dark', .3)]
    prof = [(28.4, -90), (39.7, -83.1), (48.6, -71.5), (54.2, -57.9), (56, -47)]
    def on(a, i, t, objs):   # on the dome between two rings of the profile
        (r0, y0), (r1, y1) = prof[i:i+2]; r, y = r0+(r1-r0)*t, y0+(y1-y0)*t; T = Vector((r1-r0, y1-y0)).normalized(); u = Vector((math.cos(a)*T.x, T.y, math.sin(a)*T.x)); v = Vector((-math.sin(a), 0, math.cos(a))); n = Vector((math.cos(a)*-T.y, T.x, math.sin(a)*-T.y)); n = -n if n.y > 0 else n; v = n.cross(u); return moved(flat(objs), Matrix.Translation((r*math.cos(a), y, 56.1+r*math.sin(a))) @ Matrix(((n.x, u.x, v.x, 0), (n.y, u.y, v.y, 0), (n.z, u.z, v.z, 0), (0, 0, 0, 1))))
    for k, a in enumerate(round_(12, math.pi/12)):
        P += on(a, 0, .5, [W(rr(-4, -2, 4, 2, .6), -.6, .9, 'frame' if k % 2 else 'dark', .25)])+on(a, 1, .5, [W(rr(-5, -4, 5, 4, 1), -.6, .8, 'frame', .3), W(rr(-3.6, -2.6, 3.6, 2.6, .6), .3, 1.4, 'dark', .2)] if k % 2 else [W(rr(-5, -7, 5, 7, 1.2), -.6, .8, 'paint', .35), *[W(rr(-3.4, z, 3.4, z+1.2, .5), .4, 1.4, 'dark', .2) for z in (-4.4, -.6, 3.2)]])
        P += on(a, 3, .5, [W(rr(-3, -5, 3, 5, .9), -.4, .9, 'accent', .3)])+on(a+math.pi/12, 2, .5, [W(rr(-5, -.7, 5, .7, .3), -.6, .8, 'frame', .25), bolt((.8, -3, 0), OX, .7, .4), bolt((.8, 3, 0), OX, .7, .4)])
        c, s = math.cos(a), math.sin(a); P += moved([W(rr(-42, -6, -26, 6, 1.4), 55, 57, 'frame', .4)]+([W(rr(-39.6, z, -28.4, z+1.5, .6), 56.4, 57.7, 'dark', .25) for z in (-4, -1, 2)] if k % 2 else [disc((56.4, -34, 0), OX, 3.4, 1.5, 'steel', .3, 32), disc((57.4, -34, 0), OX, 1.8, 1, 'dark', .2, 6)]), Matrix.Translation(C0) @ Matrix.Rotation(-a, 4, 'Y'))
    lo = [(27, .2), (43, .2), (65, 22.1), (65, 30.1), (62, 34.1), (57, 34.1), (27, 4.1)]; up = [(58.4, 83.8), (54.6, 97.6), (42, 110.3), (28.1, 114), (19.6, 105.5), (49.8, 75.2), (51.9, 77.3)]; J = []
    for q, c, a in ((lo, (54, 11.2), -45), (up, (48.3, 104), 45)):
        i = [(x*.93+42*.07, z*.93+(17 if q is lo else 95)*.07) for x, z in q]; b = loft('claw', [[(x, y, z) for x, z in ccw(r)] for y, r in ((-16.5, i), (-11.6, q), (36.5, q))], 'paint'); J += [bevel(b, .7, 3, 25)]
        M = Matrix.Translation((c[0], 12, c[1])) @ Matrix.Rotation(math.radians(-a), 4, 'Y'); J += moved([W(rr(-22, -9 if q is lo else -5.4, 22, 9 if q is lo else 5.4, 2), -1, .8, 'frame', .4), W(rr(-19, -6.4 if q is lo else -3.4, 6, 6.4 if q is lo else 3.4, 1.2), .4, 1.5, 'paint', .3), W(rr(10, -3, 19, 3, 1), .4, 1.6, 'dark', .3)]+[W(rr(y, -2.4, y+2, 2.4, .6), 1.2, 2.1, 'dark', .25) for y in range(-16, 4, 4)]+[bolt((.8, y, z), OX, .8, .5) for y in (-20, 20) for z in (-3.6, 3.6)], M)
        J += [F(ccw([(x*.7+44*.3, z*.7+(17 if q is lo else 95)*.3) for x, z in q]), 36, 38, 'frame', .4)]
    P += both_x(J)+[B(-28, -30, .1, 28, -12, 6, 'frame', .6), B(-24, -34, .1, 24, -8, 3, 'dark', .5)]+both_x([bolt((x, -32, 3), Z, .9, .5) for x in (8, 20)])
    return join('mfsmain', flat(P))
MMAIN = [((-54, -48, 30), (54, -2, 82)), ((-30, -48, 4), (30, -2, 108)), ((-42, -48, 16), (42, -2, 96)), ((-46, -72, 34), (46, -48, 78)), ((-34, -84, 24), (34, -48, 88)), ((-28, -98, 32), (28, -84, 80)), ((36, -16, 4), (64, 36, 32)), ((-64, -16, 4), (-36, 36, 32)), ((28, -16, 82), (57, 36, 112)), ((-57, -16, 82), (-28, 36, 112))]

def mfs_base():
    """wall plate behind the wheel with a hazard border"""
    q = [(91.5, 82.7), (26.1, 148.1), (-26.1, 148.1), (-91.5, 82.7), (-91.2, 29.3), (-61.9, 0), (61.9, 0), (91.2, 29.3)]; f = [(84.6, 77.7), (32.4, 130), (-32.4, 130), (-84.6, 77.7), (-84.4, 35), (-50, 0), (50, 0), (84.4, 35)]; at = lambda k: [(x*k, 64+(z-64)*k) for x, z in f]
    b = loft('plate', [[(x, y, z) for x, z in ccw(r)] for y, r in ((-32.4, f), (-20.1, q), (31.9, q))], 'paint'); cut(b, F(ccw(at(.7)), -60, -29, 'dark', 0)); P = [bevel(b, .7, 3, 20)]
    e = F(ccw(at(.965)), -33.8, -31, 'dark', 0); cut(e, F(ccw(at(.74)), -60, 0, 'dark', 0)); P.append(bevel(e, .4, 2, 25))
    A, C = at(.95), at(.755)
    for i in range(8):   # slanted yellow blocks along the border
        a0, a1, c0, c1 = (Vector(v) for v in (A[i], A[i-1], C[i], C[i-1])); L = (a1-a0).length; n = max(2, round(L/15)); sl = .16
        for k in range(n):
            t0, t1 = (k+.2)/n, (k+.72)/n; g = [a0.lerp(a1, min(1, t0+sl/2)), a0.lerp(a1, min(1, t1+sl/2)), c0.lerp(c1, t1), c0.lerp(c1, t0)]; P.append(F(ccw([tuple(v) for v in g]), -34.5, -33.2, 'accent', .25, 2))
    P += [F(rr(-52, 58, 52, 70, 2), -31, -27.6, 'frame', .5), F(rr(-8, 24, 8, 108, 2), -31.6, -27.6, 'frame', .5), ringy(12, 26, -32.4, -28, 'frame', .6, (0, 0, 64)), ringy(.01, 13, -31.4, -28, 'dark', .5, (0, 0, 64)), ringy(.01, 6, -33, -30, 'steel', .4, (0, 0, 64), 48)]+[bolt((20*math.cos(a), -32.4, 64+20*math.sin(a)), (0, -1, 0), 1.3, .8) for a in round_(8)]
    P += both_x([F(ccw([(14, 76), (48, 76), (40, 84), (22, 102), (14, 102)]), -30.2, -28.4, 'dark', .4), F(ccw([(14, 52), (50, 52), (50, 44), (32, 26), (14, 26)]), -30.2, -28.4, 'dark', .4)]+[F(rr(17, z, 40, z+2.2, .8), -31, -29.6, 'frame', .3) for z in (32, 36.4, 40.8, 45.2, 79, 83.4)])
    M = lambda x, z, a: Matrix.Translation((x, 4, z)) @ Matrix.Rotation(math.radians(-a), 4, 'Y'); s = []   # outer rim: sloping sides, walls
    s += moved([W(rr(-21, z0, 23, z0+30, 2.4), -.8, 1, 'frame', .4) for z0 in (-37, 7)]+[W(rr(-17, z0+4, 19, z0+26, 1.8), .6, 1.9, 'paint', .4) for z0 in (-37, 7)]+[W(rr(y, z0+8, y+3, z0+22, 1), 1.4, 2.5, 'dark', .3) for z0 in (-37, 7) for y in range(-10, 13, 6)], M(58.8, 115.4, 45))
    s += moved([W(rr(-21, -22, 23, 22, 2.4), -.8, 1.2, 'frame', .4), W(rr(-12, -12, 14, 12, 2), .8, 3, 'paint', .6), W(rr(-7, -6, 9, 6, 1.4), 2.4, 4.2, 'dark', .4)]+[bolt((1.2, y, z), OX, 1.1, .7) for y in (-17, 19) for z in (-17, 17)], M(91.3, 56, 0)); P += both_x(s)+[H(rr(-20, -16, 20, 28, 2.4), 147.4, 149, 'frame', .4)]+[H(rr(-15, y, 15, y+3, 1), 148.6, 149.8, 'dark', .3) for y in range(-10, 23, 6)]
    return join('mfsbase', flat(P))
MBASE = [((-91, -32, 29), (91, 31.9, 82)), ((-62, -32, 0), (62, 31.9, 112)), ((-30, -32, 100), (30, 31.9, 148)), ((-76, -30, 14), (76, 31.9, 97))]

def mfs_cell():
    """glass canister along x with a green core between two steel heads"""
    def head(s):
        o = [lathe([(.01, 30), (15.6, 30), (16, 30.6), (16, 43), (13, 47.4), (.01, 47.4)], (0, 0, 0), OX, 'frame', .35, 64), lathe([(.01, 25.8), (11, 25.8), (14.6, 30.4), (.01, 30.4)], (0, 0, 0), OX, 'steel', .3, 64), lathe([(9.4, 46), (12, 46), (11.4, 48), (9.4, 48)], (0, 0, 0), OX, 'steel', .2, 64), lathe([(.01, 46.6), (8, 46.6), (8, 47.4), (.01, 47.4)], (0, 0, 0), OX, 'dark', .1, 48), lathe([(1.4, 46.8), (3.4, 46.8), (3.4, 48), (1.4, 48)], (0, 0, 0), OX, 'steel', .2, 32)]
        o += [lathe([(15, x), (15.99, x), (15.99, x+1), (15, x+1)], (0, 0, 0), OX, 'dark', .12, 64) for x in (33, 41.4)]+[moved([B(35.4, -2.6, 14.6, 40, 2.6, 15.98, 'dark', .3)], Matrix.Rotation(a, 4, 'X')) for a in round_(6)]+[bolt((37.7, 15.7*math.cos(a), 15.7*math.sin(a)), (0, math.cos(a), math.sin(a)), .5, .2, 'steel', 'socket') for a in round_(6)]+[moved([B(46.8, -.8, 3.6, 48, .8, 7.6, 'steel', .15)], Matrix.Rotation(a, 4, 'X')) for a in round_(3)]
        return moved(flat(o), Matrix.Rotation(0 if s > 0 else math.pi, 4, 'Z'))
    P = head(1)+head(-1)+[disc((-27, 0, 0), OX, 5.6, 54, 'lamp', .3, 40)]+[lathe([(4, x), (7.4, x), (7.4, x+1.2), (4, x+1.2)], (0, 0, 0), OX, 'steel', .2, 48) for x in np.arange(-22.6, 22, 11)]+[disc((-31, 11.6*math.cos(a), 11.6*math.sin(a)), OX, .7, 62, 'steel', .1, 16) for a in round_(4, math.pi/4)]
    return join('mfscell', flat(P))
def cell_glass():
    n = 24
    for i in range(n):
        a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; p = lambda t, x: (x, 15.7*math.cos(t), 15.7*math.sin(t)); yield ('textures/sfx/chiglass1blue', p(b, -30.4), p(a, -30.4), p(a, 30.4), p(b, 30.4), (((i+1)/n*3, 0), (i/n*3, 0), (i/n*3, 1), ((i+1)/n*3, 1)))
MCELL = [([(16*math.cos(a), 16*math.sin(a)) for a in round_(8)], -48, 48)]

def arch(r, y0, y1, z0, m, e, c=56.2, n=28): return F([(r, z0)]+[(r*math.cos(a), c+r*math.sin(a)) for a in np.linspace(0, math.pi, n+1)]+[(-r, z0)], y0, y1, m, e, 3)
def mfs_chamber():
    """tunnel with a glass roof; the canister lies in the trough and the two flaps turn round it"""
    P = [arch(40.6, -117.5, -92.5, 0, 'paint', .9), arch(29.6, -129.4, -110, 0, 'frame', .8), arch(41.8, -114, -110.6, 1, 'frame', .4), arch(41.8, -99.6, -96.2, 1, 'frame', .4), arch(34, -93, -89.6, 1, 'dark', .5), arch(29.3, -91, -78, 0, 'frame', .6), ringy(.01, 21, -131, -128.6, 'dark', .5, (0, 0, 56.2)), ringy(20, 23.6, -132, -128.6, 'steel', .5, (0, 0, 56.2)), F(rr(-19, 8, 19, 24, 2), -130.6, -128.8, 'dark', .4)]+[F(rr(-16, z, 16, z+2, .8), -131.6, -130, 'frame', .3) for z in (10.6, 14.6, 18.6)]+[bolt((26*math.cos(a), -129.4, 56.2+26*math.sin(a)), (0, -1, 0), 1, .6) for a in np.linspace(0, math.pi, 7)]+[B(-10, -131, 54.6, 10, -130, 57.8, 'frame', .3)]
    for s in (-1, 1): P += [W(rr(-116, 8, -94, 40, 2), *sorted((s*40, s*41.6)), 'dark', .4)]+[W(rr(-113.6, z, -96.4, z+2.4, 1), *sorted((s*41, s*42.6)), 'frame', .35) for z in (12, 17, 22, 27, 32)]+[W(rr(-111, 48, -99, 56, 1.4), *sorted((s*40, s*41.8)), 'frame', .35), disc((s*41.4 if s > 0 else -42.6, -105, 52), OX, 2.2, 1.2, 'lamp', .2, 24)]
    # trough: solid body, a round channel of radius 21.8 and room for the flaps
    side = [(-79, 0), (59, 0), (83.9, 26), (83.9, 56), (60, 56), (60, 43), (-55, 43), (-55, 56), (-79, 56)]
    b = W(ccw(side), -29.2, 29.2, 'paint', 0); cut(b, lathe([(.01, -55.6), (21.8, -55.6), (21.8, 60.2), (.01, 60.2)], (0, 0, 56), Y, 'dark', 0, 96), lathe([(.01, -90), (16.8, -90), (16.8, 90), (.01, 90)], (0, 0, 56.1), Y, 'dark', 0, 64)); P.append(bevel(b, .5, 2, 25))
    ends = []
    for y0, y1 in ((-79, -55.1), (60, 83.9)):
        o = arch(29.3, y0, y1, 55.6, 'paint', 0); cut(o, lathe([(.01, y0-5), (16.8, y0-5), (16.8, y1+5), (.01, y1+5)], (0, 0, 56.1), Y, 'dark', 0, 64)); ends += [bevel(o, .6, 3, 25), arch(31.2, y0+4, y1-4, 54, 'frame', .5), ringy(16.4, 19.6, y1-1.4 if y0 < 0 else y0-1, y1+.6 if y0 < 0 else y0+1, 'steel', .4)]+[bolt((29.4*math.cos(a), yy, 56.2+29.4*math.sin(a)), (0, d, 0), .7, .4) for a in np.linspace(.35, math.pi-.35, 6) for yy, d in ((y0+3.6, -1), (y1-3.6, 1))]
        ends += [q for a in np.linspace(math.pi*.18, math.pi*.82, 4) for q in moved([W(rr(-5, -5, 5, 5, 1.2), 30.6, 32.4, 'dark', .35), W(rr(-3, -3.4, 3, 3.4, .8), 32, 33.2, 'frame', .25)], Matrix.Translation((0, (y0+y1)/2, 56.2)) @ Matrix.Rotation(-a, 4, 'Y'))]
    P += ends
    P += [lathe([(17.2, 83), (27.4, 83), (27.4, 84.6), (26, 86), (18.4, 86), (17.2, 85)], C0, Y, 'frame', .4, 96), ringy(16.6, 18.4, 84.6, 86.8, 'steel', .3)]+[bolt((22.6*math.cos(a), 86, 56.1+22.6*math.sin(a)), Y, 1, .6) for a in round_(8)]
    for s in (-1, 1):
        x = lambda a, b: sorted((s*a, s*b)); P += [W(ccw([(-75, 37), (-59, 46.4), (-12, 21), (51, 21), (64, 34.6), (80, 27.6), (80, 21), (66, 25), (57.4, 4), (-12, 4), (-22, 9), (-62, 36), (-75, 29)]), *x(28.8, 31.2), 'frame', .5), W(rr(-6, 7, 48, 17.6, 1.6), *x(30.8, 32), 'dark', .35)]+[W(rr(y, 8.6, y+9, 16, 1), *x(31.6, 32.8), 'frame', .3) for y in (-4, 7, 18, 29, 38)]+[W(rr(-40, 32, -2, 41, 1.6), *x(28.8, 30.2), 'frame', .4), W(rr(6, 28, 48, 40, 1.6), *x(28.8, 30.2), 'dark', .4)]+[W(rr(y, 30, y+3, 38, 1), *x(29.8, 30.9), 'frame', .3) for y in range(10, 44, 6)]+[W(rr(-74, 4, -34, 22, 2), *x(28.8, 30.4), 'dark', .4)]+[W(rr(-71, z, -37, z+2, .8), *x(30, 31.2), 'frame', .3) for z in (7, 11, 15)]+[bolt((s*31.2, y, z), (s, 0, 0), .9, .5) for y, z in ((-67, 37.6), (-30, 26), (72, 26.4))]
        P += [B(min(s*22.4, s*29), -55, 42.4, max(s*22.4, s*29), 60, 44.4, 'steel', .4)]+[bolt((s*26, y, 44.4), Z, .7, .4) for y in range(-48, 60, 16)]
    P += [tube('rib', [(26.4*math.cos(a), y, 57+26.4*math.sin(a)) for a in np.linspace(0, math.pi, 15)], .8, 'steel', 1.2, 10) for y in (-16, 22)]
    return join('chamber', flat(P))
def chamber_glass():
    q = [(26, 44.4), (26, 57.4), (24, 67.5), (18.4, 76), (9.9, 81.4), (0, 83.5)]; q = q+[(-x, z) for x, z in q[-2::-1]]; n = len(q)-1
    for i, (a, b) in enumerate(zip(q, q[1:])): yield ('textures/sfx/chiglass1blue', (a[0], -56, a[1]), (a[0], 60.6, a[1]), (b[0], 60.6, b[1]), (b[0], -56, b[1]), ((0, i/n*2), (3, i/n*2), (3, (i+1)/n*2), (0, (i+1)/n*2)))
MCHAMBER = [((-41, -117.5, 0), (41, -92.5, 90)), ((-29, -130, 0), (29, -55, 80)), ((-29, 60, 26), (29, 85, 80)), ((-31, -55, 0), (31, 60, 34)), ((-31, -55, 34), (-22, 60, 64)), ((22, -55, 34), (31, 60, 64)), ((-20, -55, 76), (20, 60, 83))]

def mfs_wheel():
    """turns between the clamps about the y axis"""
    c = (0, 0, 0); r = lambda *a, **k: ringy(*a, c=c, **k); P = [r(46.6, 53.2, -15.8, 15.8, 'paint', .8), r(40, 47, -11, 11, 'frame', .6), r(.01, 41, -6, 6, 'dark', .4), r(.01, 16, -13, 13, 'frame', .8), r(.01, 9.4, -15, 15, 'steel', .6, n=64), r(.01, 4, -16.2, 16.2, 'dark', .4, n=6)]+[r(52, 54.3, y, y+3, 'steel', .4) for y in (-14.6, 11.6)]+[r(28, 31, -8, 8, 'steel', .5)]
    for a in round_(8): P += moved([W(ccw([(-12, -5), (12, -5), (10, 5), (-10, 5)]), 14, 42, 'paint', .8)]+[F(rr(19, -2.4, 38, 2.4, 1), *sorted((s*9.4, s*12.6)), 'dark', .4) for s in (-1, 1)], Matrix.Rotation(a, 4, 'Y'))
    for a in round_(16): P += moved([W(rr(-8.4, -7.4, 8.4, 7.4, 1.2), 52.6, 54.3, 'frame', .35)]+[B(50, s*15.9-.7, -1.6, 52.4, s*15.9+.7, 1.6, 'steel', .3) for s in (-1, 1)], Matrix.Rotation(a, 4, 'Y'))+[bolt((49.4*math.cos(a+.2), s*15.8, 49.4*math.sin(a+.2)), (0, s, 0), .9, .5) for s in (-1, 1)]
    return join('mfswheel', flat(P))
MWHEEL = [([(-16, -20), (16, -20), (16, 20), (-16, 20)], -50, 50), ([(-16, -50), (16, -50), (16, 50), (-16, 50)], -20, 20), ([(-16, -38), (16, -38), (16, 38), (-16, 38)], -38, 38)]
