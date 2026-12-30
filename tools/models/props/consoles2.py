# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""CPU complex: the communication centre with its folding seat, the round generator in the floor. Delta Labs: a flat desk monitor."""
from cages import *
from furniture import sheet

def both_y(objs):
    """the parts and their mirror image at y = 0"""
    out = flat(objs); new = []
    for o in out: m = link(bpy.data.objects.new('m', o.data.copy())); m.data.transform(Matrix.Diagonal((1, -1, 1, 1))); m.data.flip_normals(); new.append(m)
    return out+new

def com_center():
    """a screen on a slanting beam, with the seat in front of it; the operator looks along +x"""
    E = lambda q, a, b, m='paint', e=.2, s=3: F(ccw(q), -b, -a, m, e, s); P = []; H2 = []   # plate from y = -b to -a
    M = lambda q, w, m='paint', e=.3, s=3: F(ccw(q), -w, w, m, e, s)   # plate through the middle
    # foot plate with a lip, tread and an arrow
    P += [H(rr(-15.7, -7.8, 39.8, 7.8, 1), 0, .35, 'frame', .12), H(ccw([(31.6, -2.2), (35.6, 0), (31.6, 2.2), (32.6, 0)]), .3, .5, 'lamp', .04, 1)]+[H(rr(x, -6, x+.8, 6, .4), .3, .55, 'dark', .1, 1) for x in np.arange(4, 30, 1.7)]+[bolt((x, y, .35), Z, .42, .25) for x in (-14.4, 38.4) for y in (-6.4, 6.4)]
    # beam: outer sleeve, inner tube, a ram beside it
    sl = [(-12, .3), (0, .3), (13.9, 14.0), (7.8, 19.9)]; b = M(sl, 2.5, 'paint', 0); cut(b, *[F(ccw([(x, z), (x+3.4, z+3.4), (x+2.6, z+4.2), (x-.8, z+.8)]), *sorted((s*2.1, s*9)), 'dark', 0) for x, z in ((-1.8, 6.6), (.4, 8.8), (2.6, 11)) for s in (-1, 1)]); P.append(bevel(b, .3, 3, 30)); P.append(M([(9, 18), (13, 14), (33, 34.6), (24, 34.6)], 1.55, 'steel', .25)); P.append(M([(7.4, 20.3), (6.6, 19.5), (13.7, 12.6), (14.5, 13.4)], 2.8, 'frame', .25))
    H2 += [disc((x, -2.4, z), (0, -1, 0), 1.25, .55, 'frame', .15, 28) for x, z in ((8.4, 14.6), (-5.2, 2.8))]+[disc((x, -2.9, z), (0, -1, 0), .6, .3, 'steel', .08, 6) for x, z in ((8.4, 14.6), (-5.2, 2.8))]+[tube('cable', [(-7, -2.9, 1), (3.4, -3.3, 10.6), (9.6, -3, 17.6), (14, -2.2, 22), (22, -2.2, 31), (24, -3, 35)], .36, 'rubber', .8, 12)]
    # seat on its post
    P += [tube('post', [(1.6, 0, 22), (17.4, 0, 6.2)], 1.15, 'dark', 1, 24), tube('post', [(3.4, 0, 20.2), (7.4, 0, 16.2)], 1.6, 'frame', 1, 24), ringed((17.2, 0, 6.4), (1, 0, -1), 1.55, 1.2, 'rubber', .3, 28), M([(-3, 21.6), (3.6, 21.0), (4.2, 22.8), (-2, 23.4)], 2.4, 'frame', .4)]
    P += [bevel(loft('pan', [[(x, y, z) for x, y in rr(x0, -w, x1, w, 2.4, 6)] for z, x0, x1, w in ((21.9, -8, 1.6, 4.6), (22.6, -11.4, 3, 7.2), (23.3, -11.6, 3.2, 7.5))], 'dark'), .2, 2, 30), sheet(lambda u, v: (-4+8*u*1.0, 8*v, 23.5+.25*u+.35*math.cos(v*3.1)*(-1)+.8*max(0, u-.55)), 'rubber', 2.0, 30, 30, .4)]
    P += [tube('welt', [(-4+u*8, s*3.1, 24.62+.25*u+.8*max(0, u-.55)-.35*math.cos(3.1*3.1/8)+.1) for u in np.linspace(-.82, .8, 14)], .12, 'dark', .5, 8) for s in (-1, 1)]; P.append(bent('grip', [(-10.8, -5.9, 23.2), (-13.5, -5.9, 21.4), (-13.5, 5.9, 21.4), (-10.8, 5.9, 23.2)], .36, 1.2, 'steel', 16, 6)); P.append(tube('foam', [(-13.5, -3.6, 21.4), (-13.5, 3.6, 21.4)], .55, 'rubber', .5, 18, .08, .5))
    # tray under the machine and the drawer with the controls
    P += [loft('tray', [[(x0, -w0, z), (x1, -w1, z), (x1, w1, z), (x0, w0, z)] for z, x0, x1, w0, w1 in ((34.4, 14.6, 38, 3.4, 2.8), (39.8, 14.6, 38.6, 6.8, 6.6), (43.6, 14.6, 39.6, 6.9, 4.2))], 'frame')]; P[-1] = bevel(P[-1], .3, 3, 20)
    f = M([(9.4, 34.4), (12.2, 31.4), (14.8, 31.4), (14.8, 41.4), (11.6, 41.4), (9.4, 39.4)], 6.5, 'frame', 0); cut(f, W(rr(-6, 35.4, -3.4, 38.6, .3), 5, 9.9, 'dark', 0), W(rr(3.5, 35.4, 6.1, 38.6, .3), 5, 9.9, 'dark', 0), W(rr(-2.8, 35.2, 2.9, 38.8, .3), 5, 9.75, 'dark', 0)); P.append(bevel(f, .2, 3, 30))
    P += [W(rr(-2.5+k*1.08, z, -1.7+k*1.08, z+.7, .15), 9.45, 10, 'lamp' if (k+j) % 4 == 1 else 'dark', .08, 2) for k in range(5) for j, z in enumerate((35.6, 36.7, 37.8))]+[W(rr(y0, 35.5, y1, 38.5, .2), 9.4, 9.95, 'dark', .05, 1) for y0, y1 in ((-5.9, -3.5), (3.6, 6))]
    H2 += [E([(10.8, 35.2), (12.2, 32), (14.8, 32), (14.8, 38.2), (12.2, 38.2)], 6.4, 8.1, 'paint', .35), E([(11.4, 39.5), (14.8, 39.5), (14.8, 43.2), (12.6, 43.2), (11.2, 42)], 5.4, 7.5, 'paint', .35)]+[bolt((13.4, -8.1, z), (0, -1, 0), .4, .25, 'steel', 'socket') for z in (33, 37.2)]
    P += [tube('hose', [(12.5, -7, 40.6), (17, -7.6, 41.4), (22, -7.3, 42.6), (24, -6.4, 45)], .5, 'rubber', .8, 14, .08, .5), tube('hose', [(12.5, 7, 40.6), (17, 7.6, 41.4), (22, 7.3, 42.6), (24, 6.4, 45)], .5, 'rubber', .8, 14, .08, .5)]
    H2 += [B(x, -7.1, 38, x+3.4, -5.6, 41, 'dark', .25) for x in (18, 23, 28, 33)]+[B(x+.6, -7.4, 38.7, x+2.8, -6.8, 40.3, 'steel', .15) for x in (18, 23, 28, 33)]
    # housing: dark core and two shaped side walls, with a round bay for the drum
    P += [M([(12.8, 43), (10.9, 54), (9, 56), (9, 58.9), (39.4, 58.9), (40.8, 57.4), (40.8, 51), (39.4, 49), (39.4, 43)], 4.4, 'dark', .3)]
    side = [(12.3, 44.4), (12.3, 51.4), (8.5, 55), (8.5, 58.4), (9.2, 59.3), (39.2, 59.3), (39.8, 58.6), (39.8, 52.4), (38.4, 51.6), (34.6, 51.6), (32.6, 45.6), (30.4, 43.4), (23, 43.4), (21, 45)]; bay = [(27.8+6.4*math.cos(a), 48.6+6.4*math.sin(a)) for a in round_(48)]
    w = F(ccw(side), -6.0, -4.2, 'paint', 0); cut(w, F(bay, -20, 0, 'dark', 0), F(rr(33.6, 54, 38.2, 57.6, .4), -20, -5.75, 'dark', 0), F(rr(10.6, 55.4, 20.4, 58.2, .4), -20, -5.75, 'dark', 0), *[F(rr(14, z, 19, z+.7, .3), -20, -5.4, 'dark', 0) for z in (47, 48.6, 50.2)]); H2.append(bevel(w, .22, 3, 30))
    rim = F([(27.8+7.4*math.cos(a), 48.6+7.4*math.sin(a)) for a in round_(48)], -6.4, -5.4, 'frame', 0); cut(rim, F(bay, -20, 0, 'dark', 0)); H2 += [bevel(rim, .15, 2, 30), F(rr(33.9, 54.3, 37.9, 57.3, .3), -5.95, -5.6, 'lamp', .04, 1)]
    H2 += [disc((27.8, -4.2, 48.6), (0, -1, 0), 6.0, 1.0, 'dark', .2, 56), disc((27.8, -5, 48.6), (0, -1, 0), 4.6, 2.0, 'frame', .5, 56), disc((27.8, -7.0, 48.6), (0, -1, 0), 3.2, .6, 'steel', .2, 48), disc((27.8, -7.5, 48.6), (0, -1, 0), 1.1, .3, 'dark', .08, 6)]+[bolt((27.8+3.9*math.cos(a), -7, 48.6+3.9*math.sin(a)), (0, -1, 0), .36, .25, 'steel', 'socket') for a in round_(8, .39)]+[bolt((x, -6, z), (0, -1, 0), .36, .22, 'steel', 'socket') for x, z in ((13.4, 45.6), (13.4, 52.4), (21.4, 53.2), (38.6, 53), (31.4, 57.8), (22, 57.8))]
    # the screen in its hood
    fr = Matrix(((0, .2747, -.9615, 11.1), (-1, 0, 0, 0), (0, .9615, .2747, 50), (0, 0, 0, 1)))   # x to the operator's right, y up the glass, z towards the operator
    o = H(rr(-4.5, -5, 4.5, 4.9, .8), -.6, .75, 'frame', 0); cut(o, H(rr(-3.35, -3.78, 3.35, 3.78, .15), -9, 9, 'dark', 0)); I = [bevel(o, .25, 3, 30), H(rr(-3.6, -4, 3.6, 4, .2), -.8, -.25, 'screen', 0)]+[bolt((x, y, .75), Z, .22, .12, 'steel', 'socket') for x in (-4, 4) for y in (-4.5, 4.4)]+[H(rr(x, -4.75, x+.9, -4.3, .1), .7, .9, 'accent' if k == 2 else 'dark', .06, 1) for k, x in enumerate((-2.4, -1.2, 0, 1.2))]; P += moved(I, fr)
    H2 += [E([(8.7, 54.8), (12.4, 51.4), (12.4, 45), (13.4, 45), (13.4, 59.2), (8.7, 59.2)], 4.1, 5.1, 'dark', .25)]
    P += [B(10.6, -5, 41.6, 14, 5, 44.6, 'frame', .4, 3), M([(8.7, 58.2), (8.7, 59.4), (12, 59.4), (12, 58.2)], 4.8, 'paint', .25)]
    # sign on top, tail with louvres, prongs, crank
    s = B(11.35, -4.1, 59.2, 13.4, 4.1, 62.7, 'dark', 0); cut(s, B(10, -3.85, 59.75, 11.5, 3.85, 62.05, 'dark', 0)); P += [bevel(s, .15, 2, 30), B(13.3, -2.6, 59.2, 14.4, 2.6, 61, 'frame', .25)]
    P += [B(39.2, -2.9, 40, 40.9, 2.9, 48.2, 'frame', .4, 3), B(40, -2.8, 50.6, 41.3, 2.8, 57.6, 'paint', .4, 3), B(38.6, -2.4, 35.2, 40, 2.4, 40, 'dark', .4, 3)]+[B(40.6, -2.2, z, 41.1, 2.2, z+.5, 'dark', .1, 1) for z in np.arange(41.4, 47.6, 1.0)]+[B(41, -1.9, 52, 41.6, 1.9, 56, 'frame', .25)]+[bolt((41.3, y, z), OX, .3, .2, 'steel', 'socket') for y in (-2.2, 2.2) for z in (51.3, 56.9)]
    H2 += [loft('prong', [[(x0, -a, z), (x1, -a, z), (x1, -b, z), (x0, -b, z)][::-1] for z, x0, x1, a, b in ((28, 39, 40.8, 6.8, 7.9), (37, 38.7, 41, 4.9, 6.7), (44, 39.4, 41, 3.8, 5.5))], 'paint'), E([(35, 43.2), (41, 43.2), (41, 44.6), (35, 45.6)], 3.4, 5.4, 'frame', .3)]; H2[-2] = bevel(H2[-2], .22, 3, 20)
    P += [B(25, -.5, 26.8, 29.4, .5, 31, 'dark', .2), B(28.2, -.65, 28.2, 37, .65, 30, 'frame', .25), B(36.4, -.7, 29.6, 42, .7, 31.2, 'frame', .25), tube('ram', [(27, 0, 30), (27, 0, 35)], .9, 'steel', 1, 20), ringed((39.6, 0, 30.4), Y, .8, 3.4, 'steel', .15, 24)]
    P += [B(16+k*3.2, -3, 59.1, 18+k*3.2, 3, 59.6, 'dark', .15, 1) for k in range(6)]
    return join('comcenter', flat(P)+both_y(H2))
def com_quads():
    BL, G = 'textures/object/bluetex2_ed', 'textures/common/entityGui'
    yield (BL, (9.38, -3.6, 35.6), (9.38, -5.8, 35.6), (9.38, -5.8, 38.4), (9.38, -3.6, 38.4), ((.58, .75), (.58, .97), (.93, .97), (.93, .75)))
    yield (BL, (9.38, 5.9, 35.6), (9.38, 3.7, 35.6), (9.38, 3.7, 38.4), (9.38, 5.9, 38.4), ((.87, .36), (.51, .36), (.51, .66), (.87, .66)))
    yield ('models/mapobjects/cpu/comcenter1', (11.45, 3.8, 59.8), (11.45, -3.8, 59.8), (11.45, -3.8, 62), (11.45, 3.8, 62), ((0, 0), (1, 0), (1, 1), (0, 1)))
    yield (G, (12.1, 3.2, 46.5), (12.1, -3.2, 46.5), (10.1, -3.2, 53.5), (10.1, 3.2, 53.5), ((0, 0), (1, 0), (1, 1), (0, 1)))
COM = [('column', [(-12, -3), (0, -3), (0, 3), (-12, 3)], 0, 6), ((-7, -2.8, 6), (13, 2.8, 14)), ((6, -2.6, 14), (24, 2.6, 24)), ((16, -2, 22), (34, 2, 35)), ((-12, -7.6, 21.8), (4, 7.6, 25)), ((9.4, -8, 31.4), (39.6, 8, 44)), ((9.5, -6.4, 44), (41, 6.4, 59.3))]

def monitor():
    """flat screen that faces -y, on a socket for its arm"""
    f = F(rr(-13.8, -9.9, 13.8, 9.9, .7), -3.3, -2.0, 'paint', 0); cut(f, F(rr(-13.12, -9.27, 13.12, 9.58, .12), -9, -2.95, 'dark', 0)); P = [bevel(f, .16, 3, 30)]
    P += [bevel(loft('back', [[(x, y, z) for x, z in rr(-a, -b, a, b, r, 6)] for y, a, b, r in ((-2.3, 13.5, 9.6, .9), (-1.9, 12.8, 9, 1.4), (-1.35, 10.8, 7, 1.8), (-1.2, 10.6, 6.8, 1.8))][::-1] if 0 else [[(x, y, z) for x, z in rr(-a, -b, a, b, r, 6)] for y, a, b, r in ((-2.3, 13.5, 9.6, .9), (-1.9, 12.8, 9, 1.4), (-1.35, 10.8, 7, 1.8), (-1.2, 10.6, 6.8, 1.8))], 'frame'), .12, 2, 25)]
    P += [F(rr(-7.4, 2.6, 7.4, 5.8, .8), -1.5, -.95, 'paint', .15, 3)]+[F(rr(-9.6+k*1.05, -5.8, -9.1+k*1.05, -3, .2), -1.4, -1.05, 'dark', .06, 1) for k in range(5)]+[F(rr(9.1-k*1.05, -5.8, 9.6-k*1.05, -3, .2), -1.4, -1.05, 'dark', .06, 1) for k in range(5)]
    P += [F(rr(-3.4, -2.8, 3.4, 2.1, .9), -1.6, -.4, 'frame', .25, 3), F(ccw([(-3, -2.2), (3, -2.2), (3, 1.5), (-3, 1.5)]), -.8, .6, 'dark', .5, 4), disc((0, .1, -2.2), Z, 2.9, 3.7, 'steel', .25, 40), disc((0, .1, -2.5), Z, 2.2, .5, 'dark', .1, 32)]+[bolt((x, -.4, z), Y, .3, .2, 'steel', 'socket') for x in (-2.8, 2.8) for z in (-2.3, 1.7)]+[bolt((x, -1.2, z), Y, .26, .15, 'steel', 'socket') for x in (-9.6, 9.6) for z in (-6.0, 6.0)]
    P += [F(rr(x, -7.4, x+w, -6.2, .2), -1.8, -1.2, m, .08, 1) for x, w, m in ((-6, 2, 'steel'), (-3.4, 1.2, 'steel'), (-1.6, 1.2, 'dark'), (.2, 1.6, 'steel'), (2.4, 2.2, 'accent'))]+[tube('cord', [(-5, -1.6, -6.8), (-5, .1, -7.4), (-4, .2, -8.4), (-2, -.6, -9.4)], .24, 'rubber', .4, 10), F(rr(11.6, -9.72, 12.4, -9.45, .1), -3.42, -3.2, 'lamp', .04, 1)]
    return join('monitor', flat(P))
def monitor_quads(): yield ('textures/common/entitygui', (-13.1, -3.02, -9.25), (13.1, -3.02, -9.25), (13.1, -3.02, 9.56), (-13.1, -3.02, 9.56))
MONITOR = [((-13.8, -3.4, -9.9), (13.8, -1.2, 9.9)), ((-3, -1.2, -2.2), (3, 3, 1.5))]

# ---- round generator in the floor; half of it, the prop mirrors it at x = 0 ----
def arc(prof, a0, a1, mat, e=.4, s=3, n=None):
    """profile (r, z) swept round the z axis from a0 to a1 degrees"""
    n = n or max(2, int(abs(a1-a0)/2.5)); o = loft('arc', [[(r*math.cos(a), r*math.sin(a), z) for r, z in prof] for a in (math.radians(a0+(a1-a0)*k/n) for k in range(n+1))], mat); bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free(); return bevel(o, e, s, 32) if e else o
def polar(objs, a, r=0, z=0): return moved(flat(objs), Matrix.Rotation(math.radians(a), 4, 'Z') @ Matrix.Translation((r, 0, z)))
def underside():
    """bottom of the generator: Mars City Underground hangs two of them upside down, so it is a front there. Half of it, x > 0"""
    lo = lambda q, a, b, m, e=.3: H(ccw(q), a, b, m, e); P = []; X = lambda y, r: math.sqrt(max(0, r*r-y*y)); Zd = (0, 0, -1)
    for k in range(6):   # ring of plates
        a = -90+30*k; P += [arc([(97, -48), (116, -48), (116, -51.4), (115, -52.2), (98, -52.2), (97, -51.4)], a+.7, a+29.3, 'paint', .3), arc([(101, -51), (112, -51), (112, -52.6), (101, -52.6)], a+8, a+22, 'frame', .25)]+[q for b in (3.4, 26.6) for r in (101, 112) for q in polar([bolt((0, 0, -52.2), Zd, 1.2, .7, 'steel', 'hex')], a+b, r)]+[arc([(103, -52), (110, -52), (110, -52.9), (103, -52.9)], a+c, a+c+1.3, 'dark', .1) for c in (10, 12.6, 15.2, 17.8)]
    # broad plate across the middle: a round hatch and two fields of holes
    P += [lo([(0, -21), (X(21, 94), -21), (94, 0), (X(21, 94), 21), (0, 21)], -51.8, -48, 'paint', .5), arc([(.01, -51), (15, -51), (15, -52.6), (13.6, -53.2), (.01, -53.2)], -90, 90, 'frame', .3), arc([(17, -51), (19.6, -51), (19.6, -52.8), (17, -52.8)], -90, 90, 'steel', .3), lo(rr(-2, -10, 2, 10, 1.4), -55, -53, 'steel', .4)]
    P += [q for a in (-75, -45, -15, 15, 45, 75) for q in polar([bolt((0, 0, -53.1), Zd, 1, .6, 'steel', 'socket')], a, 12)]+[lo(rr(27, -14, 77, 14, 3), -52.6, -51, 'frame', .3)]+[disc((30.5+i*4.2+(j % 2)*2.1, -10.5+j*4.2, -52.3), Zd, 1.45, .5, 'dark', 0, 14) for i in range(11) for j in range(6)]+[bolt((x, y, -51.8), Zd, 1, .6, 'steel', 'hex') for x in (24, 81) for y in (-16, 16)]
    # cooling fins on one side, two covers and a cable tray on the other
    P += [lo([(0, 24), (X(24, 94), 24), (X(58, 94), 58), (0, 58)], -50.4, -48, 'dark', .2)]+[lo([(0, y), (X(y+2.6, 92), y), (X(y+2.6, 92), y+2.6), (0, y+2.6)], -52.4, -49, 'steel' if k % 4 == 0 else 'frame', .3) for k, y in enumerate(np.arange(25.4, 57, 4.4))]
    P += [lo([(0, 61), (X(61, 94), 61), (X(76, 94), 76), (X(90, 94), 90), (0, 93.6)], -51.8, -48, 'paint', .4), lo(rr(-1, 66, 46, 80, 2), -52.5, -51, 'frame', .3)]+[lo(rr(5+k*8, 68, 10+k*8, 78, 1), -52.9, -52, 'dark', .15) for k in range(5)]
    P += [lo([(0, -24), (X(24, 94), -24), (X(46, 94), -46), (0, -46)], -51.4, -48, 'frame', .4), lo(rr(6, -42, 40, -28, 2), -52.4, -51, 'paint', .4), lo(rr(48, -42, 74, -28, 2), -52.4, -51, 'paint', .4), lo(rr(52, -39, 62, -31, 1), -52.8, -52, 'accent', .2), lo(rr(16, -36.4, 30, -33.6, .8), -53.8, -52, 'steel', .3)]+[bolt((x, y, -52.4), Zd, .9, .5, 'steel', 'socket') for x in (8.6, 37.4, 50.6, 71.4) for y in (-39.6, -30.4)]
    P += [lo([(0, -49), (X(49, 94), -49), (X(66, 94), -66), (0, -66)], -49.8, -48, 'dark', .2)]+[disc((0, y, -51.2), OX, 1.9, X(y, 93)-2, 'rubber' if k % 2 else 'steel', .1, 20) for k, y in enumerate((-52, -56, -60, -64))]+[lo(rr(x, -66, x+3, -49, .6), -53.6, -49, 'frame', .3) for x in (8, 30, 52)]
    P += [lo([(0, -69), (X(69, 94), -69), (X(80, 94), -80), (X(90, 94), -90), (0, -93.6)], -51.8, -48, 'paint', .4)]+[lo(rr(4, -76+k*-4.4, 40-k*5, -73.6-k*4.4, .9), -52.4, -51.4, 'dark', .15) for k in range(4)]
    return flat(P)
def generator():
    P = underside()+[arc([(.01, -30), (117, -30), (117, -49.4), (.01, -49.4)], -90, 90, 'dark', 0), arc([(99, -24), (101.6, -24), (101.6, 12.4), (99, 9)], -90, 90, 'dark', .3), arc([(100.4, 8), (100.4, 11.4), (102.6, 12.5), (107, 11.6), (117.2, 7), (118.3, 5.2), (118.3, 1), (112, 1)], -90, 90, 'paint', .6)]
    P += [arc([(110, 1.4), (110, -51), (115.6, -51), (115.6, 1.4)], -90, 90, 'dark', 0), arc([(114, -.4), (117.4, -.4), (117.4, -2.6), (114, -2.6)], -90, 90, 'steel', .3), arc([(114, -48.4), (118, -48.4), (118, -52), (114, -52)], -90, 90, 'frame', .5)]
    for k in range(6):   # outside: cover plates between posts
        a = -90+30*k; P += [arc([(114, -4), (117.8, -4), (117.8, -15), (114, -15)], a+3, a+27, 'frame', .6), arc([(114, -17), (117.2, -17), (117.2, -33), (114, -33)], a+3, a+27, 'paint', .5), arc([(114, -35.6), (117.8, -35.6), (117.8, -46), (114, -46)], a+3, a+27, 'frame', .6), arc([(116, -19.4), (117.8, -19.4), (117.8, -30.6), (116, -30.6)], a+5, a+14.6, 'dark', .3), arc([(116, -6.6), (118.2, -6.6), (118.2, -9.4), (116, -9.4)], a+6, a+24, 'steel', .4)]
        P += [arc([(117, z), (118.2, z), (118.2, z-1.5), (117, z-1.5)], a+5.8, a+13.8, 'frame', .2, 2) for z in (-21, -24, -27)]+polar([disc((0, 0, 0), OX, 5.4, 1.2, 'frame', .3, 40), disc((1, 0, 0), OX, 3.2, .7, 'steel', .2, 6)], a+20, 116.8, -25)+[q for b in (3.9, 26.1) for z in (-6, -13, -38, -43.6) for q in polar([bolt((0, 0, 0), OX, .8, .5, 'steel', 'socket')], a+b, 117.8, z)]
        if k: P += polar([B(-5, -2.6, -50, 1.3, 2.6, .6, 'steel', .6, 3)], a, 117)
        P += polar([bolt((0, 0, 0), Z, 1.8, .9), disc((0, 0, -.6), Z, 3, .7, 'steel', .2, 28)], a+15, 109.6, 10.4)
    # trough: floor, pipes, pale insulation held by clamps
    P += [arc([(58, -20), (102, -20), (102, -10.4), (58, -10.4)], -90, 90, 'dark', 0), arc([(88.6, -12), (99.4, -12), (99.4, 1.2), (97.6, 2.6), (90, 2.6), (88.6, 1)], -90, 90, 'lamp', .8, 4), arc([(60.4, -12), (67.6, -12), (67.6, -.4), (66.4, .8), (61.8, .8), (60.4, -.4)], -90, 90, 'lamp', .8, 4)]
    P += [arc([(r+q*math.cos(t), z+q*math.sin(t)) for t in round_(20)], -90, 90, m, 0, 1, 72) for r, z, q, m in ((78, -6, 6.4, 'rubber'), (86.2, -7.2, 2.2, 'steel'), (70, -7.6, 1.9, 'steel'))]+[arc([(r+7*math.cos(t), -6+7*math.sin(t)) for t in round_(20)], a, a+1.6, 'frame', .3, 2, 2) for r in (78,) for a in range(-87, 86, 9)]
    for a in (-90, -58, -30, 30, 58, 90): P += arc_clamp(a)
    # machine block on the side: housing, cylinders, manifold
    I = [bevel(loft('block', [[(x, y, z) for x, y in ccw([(62, -15), (99, -19), (99, 19), (62, 15)])] for z in (-14, 5)], 'frame'), 1.2, 4, 25), H(ccw([(66, -11), (94, -14), (94, 14), (66, 11)]), 4, 7.4, 'paint', .8, 4)]
    I += [disc((74, y, 6), Z, 4.6, 5.2, 'steel', .7, 40) for y in (-5.6, 5.6)]+[disc((74, y, 11), Z, 2.8, 1.0, 'dark', .25, 6) for y in (-5.6, 5.6)]+[disc((86, 0, 6.6), Z, 6.4, 3.8, 'frame', .7, 48), disc((86, 0, 10.2), Z, 4.4, 1.0, 'dark', .3, 40)]+[bolt((86+5.4*math.cos(q), 5.4*math.sin(q), 10.4), Z, .6, .4) for q in round_(8)]
    I += [tube('pipe', [(70, y, 3), (69.6, y, 9), (64, y, 12.6), (55, y*.9, 11.4)], r, 'steel', 1.4, 20) for y, r in ((-9.6, 1.5), (0, 2.0), (9.6, 1.5))]+[tube('hose', [(92, s*9, 6), (93, s*13, 9.4), (88, s*19, 7.6), (84, s*25, 0), (80, s*30, -5)], 1.9, 'rubber', 1.6, 18, .3, 1.6) for s in (-1, 1)]+[tube('hose', [(78, s*11, 6), (79, s*16, 9), (75, s*22, 5), (72, s*28, -4)], 1.4, 'steel', 1.4, 16) for s in (-1, 1)]
    I += [bolt((x, y, 7.4), Z, .9, .5, 'steel', 'socket') for x, y in ((68, -9), (68, 9), (92, -11), (92, 11))]+[H(rr(94.4, -8, 97.6, 8, .8), 4.6, 6.2, 'accent', .3)]; P += flat(I)
    # hub: stepped dome with a dished cover
    P += [arc([(0.01, -20), (59, -20), (59, -2), (57.6, .4), (49.4, 5.8), (43.6, 12.0), (42, 12.6), (39.4, 12.2), (30, 6.4), (18, 3.0), (0.01, 2.2)], -90, 90, 'paint', .5, 3), arc([(56, -6), (61, -6), (61, -2.6), (58.6, .4), (56, .4)], -90, 90, 'steel', .4), arc([(30, 5), (32.6, 9.2), (30.6, 8.6), (28, 5.4)], -90, 90, 'steel', .15), arc([(0.01, 1), (11, 1), (11, 4), (9.4, 5), (0.01, 5)], -90, 90, 'frame', .4), arc([(0.01, 4), (6, 4), (6, 5.8), (0.01, 5.8)], -90, 90, 'dark', .2)]
    P += [arc([(14, 2), (27, 4.6), (27, 5.8), (14, 3.4)], a-3.2, a+3.2, 'frame', .25, 2, 3) for a in range(-81, 90, 18)]+[q for a in range(-80, 90, 20) for q in polar([bolt((0, 0, 0), Z, 1.0, .6)], a, 41, 12.2)]
    sl = Matrix.Rotation(math.radians(36), 4, 'Y')
    for a in (-60, -20, 20, 60): P += polar(moved([H(rr(-3.2, -9, 3.2, 9, 1.2), -.6, .8, 'frame', .3, 3), H(rr(-1.8, -7.4, 1.8, -1, .7), .6, 1.2, 'dark', .15), H(rr(-1.8, .6, 1.8, 7.4, .7), .6, 1.2, 'steel', .2)], sl), a, 53, 3.6)
    return join('generator', P)
def arc_clamp(a):
    I = [B(86.4, -4.4, -12, 101, 4.4, 5.6, 'frame', .9, 4), B(89, -2.4, 5, 98.6, 2.4, 7, 'dark', .4, 3), B(58.6, -3.4, -12, 69.6, 3.4, 3.4, 'frame', .8, 4), B(69, -1.8, -9, 87, 1.8, 2.2, 'steel', .6, 3)]+[bolt((x, y, z), Z, .8, .5) for x, z in ((88, 5.6), (99.8, 5.6)) for y in (-3.2, 3.2)]; q = polar(I, a)
    if abs(a) < 90: return q
    box = H(rect(0, -200, 200, 200), -60, 60, 'dark', 0); R = []
    for o in q:
        if max(v.co.x for v in (o.matrix_world @ w.co if 0 else w for w in o.data.vertices)) <= .01: continue
        cut(o, link(bpy.data.objects.new('box', box.data.copy())), op='INTERSECT'); R.append(o)
    bpy.data.objects.remove(box); return R
GENERATOR = [('column', [(118.3*math.cos(a), 118.3*math.sin(a)) for a in round_(16)], -52.3, 1), ('column', [(57*math.cos(a), 57*math.sin(a)) for a in round_(12)], 1, 6), ('column', [(43*math.cos(a), 43*math.sin(a)) for a in round_(12)], 6, 12.4)]+[('column', ccw([(r*math.cos(b), r*math.sin(b)) for r, b in ((100.5, a), (118, a), (118, a+math.pi/8), (100.5, a+math.pi/8))]), 0, 9) for a in round_(16)]+[((s*62 if s > 0 else -99, -17, 0), (99 if s > 0 else -62, 17, 8)) for s in (1, -1)]
