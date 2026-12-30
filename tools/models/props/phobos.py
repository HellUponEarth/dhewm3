# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for the Phobos labs of Resurrection of Evil: the kite shaped door of the monorail (two leaves that slide aside, a foot that sinks into the floor) and its
frame. Both faces of a leaf are modelled, and nothing of it reaches past y = +-32, because the leaves run just behind the frame."""
from reactor import *
from boxes import inset

def half(q): return q+[(-x, z) for x, z in q[::-1] if x]
def pair(f): return [q for s in (-1, 1) for q in f(lambda a, b, s=s: sorted((s*a, s*b)), s)]

# --- door ----------------------------------------------------------------------------------------------------------------------------------------------
FACE, BACK = 31.7, 27.6                                                                                                    # the raised kite and the plain rest of the leaf
LEAF = [(.15, 132.4), (25.3, 132.4), (59.4, 76.6), (96.1, 76.6), (96.1, 320.1), (.15, 320.1), (.15, 256), (16, 256), (16, 240), (8, 232), (.15, 232)]
KITE = [(.9, 134.6), (26.6, 134.6), (60.4, 79.4), (83.6, 79.4), (55.6, 279), (22, 290), (22, 314), (.9, 314), (.9, 259), (19, 259), (19, 238.6), (9.4, 229), (.9, 229)]
POCKETS = ([(23.4, 283.6), (24, 262.4), (22.2, 235.8), (13.6, 227.2), (12, 222.4), (38, 214.6), (49.4, 224), (46.8, 262), (40.6, 276.6)], [(6, 220.6), (6, 146), (30, 146), (45.6, 157.4), (53.4, 180), (50.6, 216.4), (39, 209.6), (13, 217.6)], [(31.4, 139.4), (61.6, 90.4), (69.6, 96), (57.6, 168.6), (50.6, 160)])
def soft_(q, r=3): return corners(ccw(q), r)
def corners(q, r, n=4):
    """round every corner of an outline with radius about r"""
    out = []; m = len(q)
    for i in range(m):
        p, a, b = Vector(q[i]), Vector(q[i-1]), Vector(q[(i+1) % m]); u, v = a-p, b-p; d = min(r, u.length*.4, v.length*.4); s, e = p+u.normalized()*d, p+v.normalized()*d
        out += [tuple(s*(1-t)**2+p*2*t*(1-t)+e*t*t) for t in (k/n for k in range(n+1))]
    return out
def slab(q, pockets, y, g, m='paint'):
    """raised plate with rounded recesses that hold a second, pillow shaped plate each"""
    o = Fy(q, *y(BACK-1, FACE), m, 0); cut(o, *[Fy(soft_(p), *y(28.4, 40), 'dark', 0) for p in pockets])
    return [bevel(o, 1.1, 3, 25)]+[Fy(soft_(inset(ccw(p), g)), *y(27.4, 30.4), m, 1.0, 4) for p in pockets]
def leaf(name, m):
    """m = 1 the leaf at +x, -1 the one at -x; the two differ in their small parts"""
    fx = lambda q: [(m*x, z) for x, z in q]; body = Fy(fx(LEAF), -BACK, BACK, 'frame', .5, 2); P = [body]
    def face(y, s):
        Q = slab(fx(KITE), [fx(p) for p in POCKETS], y, 1.5)
        # finger slots in groups, one group to a recess
        Q += [Fy(rr(min(m*13.4, m*21), z, max(m*13.4, m*21), z+2.4, .9), *y(30.1, 30.9), 'dark', .25, 2) for z in (158, 163.6, 169.2, 174.8)]
        Q += [Fy(rr(min(m*29, m*35), z, max(m*29, m*35), z+2.4, .9), *y(30.1, 30.9), 'dark', .25, 2) for z in (240, 245.6, 251.2)]
        # grip lug beside the porthole, guard round it
        Q += [Fy(fx([(18.6, 261.4), (18.6, 238.8), (9.2, 229.4), (1, 229.4), (1, 232), (8, 232), (16, 240), (16, 256), (1, 256), (1, 261.4)]), *y(24, FACE+.2), 'steel', .5, 3)]
        Q += [Fy(rr(min(m*34, m*39.6), 184, max(m*34, m*39.6), 200, 1.4), *y(30, FACE), 'frame', .5, 3), Fy(rr(min(m*35.4, m*38.2), 186.4, max(m*35.4, m*38.2), 197.6, 1), *y(31, FACE+.25), 'steel', .3, 2)]
        # seam strip along the closing edge and the plain outer plate with its lifting eyes
        Q += [Fy(rr(min(m*.2, m*3.6), z0, max(m*.2, m*3.6), z1, .5), *y(28, FACE-.7), 'rubber', .4, 2) for z0, z1 in ((136, 227.4), (263.4, 312))]
        Q += [Fy(rr(min(m*88, m*93), z, max(m*88, m*93), z+20, 1.5), *y(BACK-.4, BACK+1), 'dark', .4, 2) for z in (112, 270)]
        P_ = [(27.4, 285.4), (53, 274), (75.4, 130), (80.6, 84.6), (63.4, 83.4)]+([(30.4, 142.6)] if (m > 0) == (s > 0) else [])
        Q += [bolt((m*x, s*(FACE-.1), z), (0, s, 0), 1.1, .3, 'steel', 'socket') for x, z in P_]
        if (m > 0) == (s < 0): Q += [Fy(rr(min(m*62.6, m*73), 118, max(m*62.6, m*73), 125, .8), *y(FACE-.3, FACE+.15), 'steel', .1, 1)]                        # maker's plate on one leaf only
        return Q
    return join(name, flat(P+pair(face)))
def door_right(): return leaf('tram_door_a', 1)
def door_left(): return leaf('tram_door_b', -1)
FOOT = [(-96.1, 0), (96.1, 0), (96.1, 75.8), (58.8, 75.8), (24.8, 131.6), (-24.8, 131.6), (-58.8, 75.8), (-96.1, 75.8)]
def door_foot():
    P = [Fy(FOOT, -BACK, BACK, 'frame', .5, 2)]; K = half([(0, 129.4), (23.4, 129.4), (57.4, 73.6), (84.2, 73.6), (81, 62), (41, 38), (11.6, 26), (7, 4), (0, 4)])
    pocket = [(6, 112), (18, 112), (44, 69), (45.6, 60), (15, 38.4), (6, 36)]
    def face(y, s):
        Q = slab(K, [pocket, [(-x, z) for x, z in pocket]], y, 1.6)
        Q += [Fy(rr(min(k*13, k*21), z, max(k*13, k*21), z+2.4, .9), *y(30.1, 30.9), 'dark', .25, 2) for k in (-1, 1) for z in (62, 67.6, 73.2, 78.8)]
        # latch in the middle that locks the three parts together, hooks at the outer corners
        Q += [Fy(half([(0, 127), (8.6, 127), (8.6, 120.6), (4.4, 117), (4.4, 104), (0, 104)]), *y(30, FACE+.25), 'steel', .5, 3), Fy(rr(-1.6, 107, 1.6, 115, 1), *y(FACE-.4, FACE+.3), 'dark', .2, 2)]
        Q += [Fy(rr(min(k*64, k*76), 60.6, max(k*64, k*76), 67.6, 1.6), *y(30.6, FACE+.2), 'frame', .5, 3) for k in (-1, 1)]
        Q += [bolt((x, s*(FACE-.1), z), (0, s, 0), 1.1, .3, 'steel', 'socket') for x, z in ((-52, 71), (52, 71), (-26, 34.6), (26, 34.6), (-3.4 if s > 0 else 3.4, 14))]
        return Q
    return join('tram_door_c', flat(P+pair(face)))
def hazard(v, p, c):
    """black and yellow band along the split between foot and leaves, on the foot's side and a hand wide"""
    x, z = np.abs(p[:, 0]), p[:, 2]; n = np.where(x < 25, 131.6-z, ((58.8-x)*55.8-(z-75.8)*34)/65.3); run = np.where(x < 25, x, 25+(131.6-z)*1.17); on = (n > -.5) & (n < 10.5) & (z < 131.9) & (z > 72) & (np.abs(p[:, 1]) > 30.6)
    k = np.modf((run+n*.8)/13+40)[0] < .5; out = c.copy(); out[on & k] = (.42, .19, .018); out[on & ~k] = (.012, .011, .010); return out
RIGHT = [((0, -32, 256), (96, 32, 320)), ((16, -32, 132), (96, 32, 256)), ((0, -32, 132), (16, 32, 232)), ((59, -32, 76), (96, 32, 132))]
LEFT = [((-b[0], a[1], a[2]), (-a[0], b[1], b[2])) for a, b in RIGHT]
FOOTS = [((-96, -32, 0), (96, 32, 76)), ('slab', [(-59, 76), (59, 76), (25, 131.8), (-25, 131.8)], -32, 32)]

# --- frame ---------------------------------------------------------------------------------------------------------------------------------------------
LOOPS = [(-58, half([(0, 358.2), (12.3, 358.2), (26.8, 334), (67.6, 319.8), (89.3, 190.7), (108.1, 59.5), (54.9, .2), (16.2, -15.3), (8.4, -37.5), (0, -39.7)])), (-64, half([(0, 358.2), (12.3, 358.2), (26.8, 334), (67.6, 319.8), (89.3, 190.7), (108.1, 59.5), (54.9, .2), (16.2, -15.3), (8.4, -37.5), (0, -39.7)])),
    (-79.4, half([(0, 347.2), (10.6, 347.2), (24.2, 325.1), (60.6, 310.7), (81.4, 189.1), (98.8, 63.7), (50.9, 9.2), (16.6, -3.9), (9.4, -24.5), (0, -26.3)]))]
INNER = [(-79.6, half([(0, 339.1), (9.2, 339.1), (21, 315.9), (52.9, 301.3), (70.3, 186.8), (84.8, 71.5), (44.6, 22.6), (13.4, 10.5), (8.1, -12.8), (0, -16.1)])), (-64.3, half([(0, 320.7), (7.3, 320.7), (17.8, 297.3), (42.4, 284.9), (56, 182.7), (67.3, 78.3), (38.4, 37.4), (10.5, 22.8), (6.8, 5.9), (0, 5.3)])),
    (-32, half([(0, 315.6), (13.9, 312.6), (16.8, 294.6), (43.9, 280.1), (59.2, 172.6), (68.7, 80.8), (36.2, 33.7), (7.5, 22.4), (2.5, 3), (0, 1.9)]))]
def grown(q, d): return inset(ccw(q), -d)
def band(loops, m, e=.5, s=2):
    """closed profile carried round an outline: one loop of points for every corner of the profile"""
    bm = bmesh.new(); V = [[bm.verts.new(p) for p in l] for l in loops]; n = len(V[0]); k = len(V)
    for i in range(k):
        for j in range(n): bm.faces.new((V[i][j], V[i][(j+1) % n], V[(i+1) % k][(j+1) % n], V[(i+1) % k][j]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return bevel(obj('band', bm, m), e, s, 30)
def frame():
    P = []; tup = lambda y, q: [(x, y, z) for x, z in q]; hole = INNER[1][1]
    # outer ring: a solid kite with the opening cut out, its mouth widened towards the visitor
    o = loft('ring', [tup(y, q) for y, q in LOOPS], 'paint'); lip = [tup(y, q) for y, q in ((-90, [(x*1.0, z) for x, z in INNER[0][1]]), INNER[0], (-64.3, hole), (-50, hole))]; c = loft('mouth', lip, 'paint'); cut(o, c)
    # long slots in the slope of both posts, a joint every quarter so that it reads as bolted sections
    lin_ = lambda z: 98.8-(z-63.7)*(98.8-81.4)/125.4
    cutters = [loft('slot', [[(s*(lin_(z)+4.6+dx), y, z) for dx, z in ((-1.2, z0), (1.2, z0), (1.2, z1), (-1.2, z1))] for y in (-90, -70.6)], 'dark') for s in (-1, 1) for z0, z1 in ((112, 168),)]
    cutters += [Fy([(s*a, z0), (s*b, z1), (s*b, z1+1.1), (s*a, z0+1.1)], -90, -77.6, 'dark', 0) for s in (-1, 1) for a, z0, b, z1 in ((60, 186.4, 100, 189.4), (76, 72, 112, 62), (46, 300, 74, 316))]
    cut(o, *cutters); P.append(bevel(o, .9, 3, 25))
    # tunnel behind the ring in two steps, with a seal where the leaves run
    lp = INNER[2][1]
    P += [band([tup(-66, grown(hole, 5)), tup(-66, grown(hole, 1.2)), tup(-49, grown(hole, 1.2)), tup(-49, grown(hole, 5))], 'frame', .5), band([tup(-50, grown(hole, 5)), tup(-50, grown(hole, .1)), tup(-46.5, grown(lp, .6)), tup(-32.2, ccw(lp)), tup(-32.2, grown(lp, 5))], 'frame', .5),
        band([tup(-36, grown(lp, 1)), tup(-36, inset(ccw(lp), 1.2)), tup(-32.3, inset(ccw(lp), 1.2)), tup(-32.3, grown(lp, 1))], 'rubber', .5)]
    # wall plate behind the ring
    w = Fy([(-96, 0), (96, 0), (96, 320), (-96, 320)], -36, -32.1, 'frame', 0); cut(w, Fy(grown(INNER[2][1], 2.6), -50, -20, 'dark', 0)); P.append(bevel(w, .5, 2, 30))
    # three fins on every shoulder, wrapped over the outer edge
    for s in (-1, 1):
        for z in (268, 262.4, 256.8, 92, 86.4, 80.8):
            a, b = (60.6+(310.7-z)*.171, 67.6+(319.8-z)*.168) if z > 200 else (98.8-(z-63.7)*.1388, 108.1-(z-59.5)*.1433); P.append(Hz([(s*x, y) for x, y in ((a-5, -79), (a-5, -80.4), (a+.4, -80.4), (b+1, -65), (b+1, -62), (b-2, -62))], z-1.4, z+1.4, 'steel', .35, 2))
    # lock housings at the crown and the foot, the latch bar of the leaves drops into them
    for z, u, m in ((343, 1, 0), (-20, -1, 1)):
        P += [Fy(half([(0, z-10), (6.6, z-10), (8.2, z-6), (8.2, z+7), (5.4, z+10), (0, z+10)]), -82.6, -74, 'frame', .8, 3), Fy(rr(-3.6, z-6.4, 3.6, z+6.4, 1.6), -83.3, -80, 'dark', .4, 2), Fy(rr(-1.7, z-5, 1.7, z+(3 if m else 5), 1), -84.1, -82, 'steel', .5, 3)]+[bolt((x, -82.5, z+zz), (0, -1, 0), .9, .4, 'steel', 'hex') for x in (-6, 6) for zz in (-6, 5)]
    # bolts in the corners of the sections only
    for s in (-1, 1): P += [bolt((s*x, -79.4, z), (0, -1, 0), 2.0, .8, 'steel', 'hex') for x, z in ((40.6, 313.4), (73, 205), (92.6, 74), (72, 42), (32, 11))]+[bolt((s*77.2, -79.4, 172), (0, -1, 0), 2, .8, 'steel', 'hex')]
    P += [bevel(loft('plate', [[(66.2+a, y, 214+b) for a, b in ((0, 0), (6.4, -.9), (4.6, 12.4), (-1.6, 12.6))] for y in (-79.9, -79)], 'steel'), .12, 1)]
    return join('tram_door_frame', flat(P))
def _bars():
    out = []; q = LOOPS[1][1]; h = INNER[2][1]; n = len(q)
    for i in range(n):
        j = (i+1) % n; poly = [q[i], q[j], h[j], h[i]]; a = sum(poly[k][0]*poly[(k+1) % 4][1]-poly[(k+1) % 4][0]*poly[k][1] for k in range(4))
        if abs(a) > 1: out.append(('slab', poly if a > 0 else poly[::-1], -79, -32))
    return out
FRAME = _bars()
