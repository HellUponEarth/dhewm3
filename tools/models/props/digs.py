# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""New models for Resurrection of Evil: ore skip, chemical container, specimen pedestal, three bladed fan, the crates that artifacts are shipped in (closed, opened
with stone tablets, and the door that came off), twin ceiling lamp, stand of the flags, a sheet of paper and a wall monitor with its speaker"""
from phobos import *
from silo import wrap

def hull(name, pts, m):
    """smallest solid around the points"""
    bm = bmesh.new(); [bm.verts.new(p) for p in pts]; r = bmesh.ops.convex_hull(bm, input=bm.verts[:]); bmesh.ops.delete(bm, geom=list({v for v in r['geom_interior'] if isinstance(v, bmesh.types.BMVert)}), context='VERTS')
    bmesh.ops.dissolve_limit(bm, angle_limit=.02, verts=bm.verts[:], edges=bm.edges[:]); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj(name, bm, m)
def plane(o, u, v):
    """matrix that carries flat parts (x across, y up, z out) onto a slanted face"""
    u, v = Vector(u).normalized(), Vector(v).normalized(); n = u.cross(v); return Matrix(((u.x, v.x, n.x, o[0]), (u.y, v.y, n.y, o[1]), (u.z, v.z, n.z, o[2]), (0, 0, 0, 1)))
def quad4(p, n): """octagon with clipped corners: half sizes p, corner n"""; a, b = p; return [(-a+n, -b), (a-n, -b), (a, -b+n), (a, b-n), (a-n, b), (-a+n, b), (-a, b-n), (-a, -b+n)]

# --- ore skip ---------------------------------------------------------------------------------------------------------------------------------------------
def dumpster():
    foot = lambda x, y0, y1, c, z: [(sx*a, b, z) for sx in (-1, 1) for a, b in ((x-c, y0), (x, y0+c), (x, y1-c), (x-c, y1))]
    tub = hull('tub', foot(43.4, -14.5, 36.8, 1.5, .1)+foot(46, -18.4, 40.1, 3.4, 4.7)+foot(54.6, -40, 40.1, 2.4, 64.7), 'paint'); rim_ = hull('rim', foot(55, -40.3, 40.1, 2.4, 65.6)+foot(55, -39.7, 40.1, 2.4, 78), 'paint')
    lid = hull('lid', foot(54.6, -39.2, 40.1, 2.4, 78.9)+[(s*x, y, z) for s in (-1, 1) for x, y, z in ((53.7, 35.5, 88.4), (47.8, 40.1, 88.4), (50.5, 20.6, 93.7), (46.9, 24.5, 99.1), (46.9, 35.5, 99.6))], 'paint')
    Fm = plane((0, -18.4, 4.7), (1, 0, 0), (0, -21.6, 60)); Lm = plane((0, -39.2, 78.9), (1, 0, 0), (0, 59.8, 14.8)); S_ = [plane((s*46, 9, 4.7), (0, s, 0), (s*8.6, 0, 60)) for s in (-1, 1)]; Bm = plane((0, 40.1, 4.7), (-1, 0, 0), (0, 0, 1))
    pan = lambda s: [(s*x, y) for x, y in ((18.5, 51), (43.5, 51), (36.5, 17), (26.5, 17))]; mid = [(-3.4, 37), (3.4, 37), (14, 17), (-14, 17)]; side = [(-27, 49), (20.5, 49), (19, 17), (-15.4, 17)]
    top = lambda s: [(s*x, y) for x, y in ((21, 50), (45, 50), (45, 13), (35, 13))]; tri = [(-11.5, 51), (11.5, 51), (2.6, 34), (-2.6, 34)]
    places = [(tub, Fm, pan(-1), (-31, 6)), (tub, Fm, pan(1), (31, 6)), (tub, Fm, mid, None), (tub, S_[0], [(-x, y) for x, y in side], (-1.6, 9)), (tub, S_[1], side, (1.6, 9)), (lid, Lm, top(-1), (-36, 7)), (lid, Lm, top(1), (36, 7)), (lid, Lm, tri, None)]; P = []
    for i, (o, M, q, lou) in enumerate(places):
        q = ccw(q); cut(o, *moved([Hz(soft_(q, 3), -2.2, 5, 'dark', 0)], M)); plate_ = Hz(soft_(inset(q, 1.5), 2.4), -3, .5, 'accent', 0); c = (sum(p[0] for p in q)/4, sum(p[1] for p in q)/4); L = []
        if lou:
            x, h = lou; n = 6 if i != 4 else 5
            for k in range(n): cut(plate_, Hz(rr(x-h, c[1]+3-n*1.55+k*3.1, x+h, c[1]+4.3-n*1.55+k*3.1, .6), -1.2, 4, 'dark', 0)); L.append(Hz([(x-h, c[1]+2.5-n*1.55+k*3.1), (x+h, c[1]+2.5-n*1.55+k*3.1), (x+h, c[1]+3.1-n*1.55+k*3.1), (x-h, c[1]+3.1-n*1.55+k*3.1)], .2, .95, 'accent', .15, 2))
        else: L += [Hz(rr(-2.6, c[1]-3.4, 2.6, c[1]+3.4, .8), .3, 1.5, 'frame', .3, 3), Hz(rr(-1.2, c[1]-2, 1.2, c[1]+2, 1), 1.3, 2, 'steel', .25, 2)]
        for j, p in enumerate(inset(q, 4.4)):
            if (i, j) != (1, 2): L.append(bolt((*p, .45), Z, .8, .45, 'steel', 'hex'))   # one bolt has gone missing
        P += moved([bevel(plate_, .4, 3, 30)]+L, M)
    # forklift slots low on three sides, pressed ribs down the back
    for M, xs in ((Fm, (-26, 26)), (S_[0], (0,)), (S_[1], (0,))): cut(tub, *moved([Hz(rr(x-10.5, 3.6, x+10.5, 6.4, 1.3), -3, 4, 'dark', 0) for x in xs], M)); P += moved([Hz(rr(x-11.6, 7, x+11.6, 7.9, .4), -.3, .7, 'frame', .3, 2) for x in xs], M)
    P += moved([Hz(rr(x-3.4, 6, x+3.4, 56, 3.3), -.4, 1.5, 'accent', .9, 4) for x in (-19, 23)]+[Hz(rr(x-1.6, 30+k*3, x+1.6, 31.3+k*3, .6), 1.2, 1.75, 'dark', .15) for x in (-19,) for k in range(7)]+[Hz(rr(-9, 38, 9, 49, .8), -.2, .6, 'steel', .15, 1)]+[bolt((x, y, .5), Z, .45, .3, 'steel', 'hex') for x in (-7.8, 7.8) for y in (39.2, 47.8)], Bm)
    P += [bevel(tub, 1.1, 3, 22), bevel(rim_, .8, 3, 22), bevel(lid, 1.1, 3, 22), hull('gap', foot(53.6, -38.8, 39.4, 2.4, 64)+foot(53.6, -38.4, 39.4, 2.4, 79.4), 'dark')]
    # hand holds let into the rim, the front one with a lip worn bright
    P += [Fy(rr(-8.6, 69.2, 8.6, 74.4, 1.2), -40.9, -39.4, 'dark', .3, 2), Fy(rr(-9.4, 74.2, 9.4, 75.6, .6), -42, -39.4, 'steel', .4, 3)]
    # trunnions that the hoist grabs; the lid turns on them
    for s in (-1, 1):
        prof = [(.01, 50), (10.4, 50), (10.4, 55.6), (8.6, 57.2), (7.4, 57.2), (6.2, 58.2), (6.2, 60.6), (5.4, 61.8), (2.6, 61.8), (2.6, 60.8), (.01, 60.8)]; P += [lathe(prof, (0, 25.5, 82.5), (s, 0, 0), 'frame', .4, 72)]
        P += [bolt((s*57, 25.5+9*math.cos(a), 82.5+9*math.sin(a)), (s, 0, 0), .9, .6, 'steel', 'hex') for a in np.linspace(.3, .3+2*math.pi, 6, endpoint=False)][:6 if s > 0 else 5]
        P += [Wx([(12.5, 80), (16.5, 80), (24, 74), (33, 74), (33, 71), (18, 71), (12.5, 76)], *sorted((s*54, s*56)), 'steel', .4, 3)]
    return join('dumpster', flat(P))
def dumpster_ink(v, p, c):
    """black and yellow slants round the rim, they meet in the middle of the front"""
    x, y, z = p.T; on = (z > 65.2) & (z < 78.4); side = np.abs(x) > 54.2; run = np.where(side, y+100, np.abs(x)); k = np.modf((run+(z-65))/12.4+20)[0] < .5; out = c.copy(); out[on & k] = (.36, .19, .03); out[on & ~k] = (.028, .017, .011); return out
DUMPSTER = [((-45, -16, .1), (45, 40, 30)), ((-50, -29, 30), (50, 40, 64.7)), ((-55, -40, 64.7), (55, 40, 79)), ((-52, -10, 79), (52, 40, 88)), ((-50, 18, 88), (50, 38, 99)), ((-61.8, 17, 75), (61.8, 34, 91))]

# --- chemical container -----------------------------------------------------------------------------------------------------------------------------------
def chem_crate():
    o = lambda d, r=4.2: rr(-23.4-d, -23.5-d, 23.4+d, 23.5+d, r, 6); ring3 = lambda q, z: [(x, y, z) for x, y in q]
    body = loft('body', [ring3(o(-2.6, 3.2), 7.8), ring3(o(-.6, 3.8), 9.4), ring3(o(-.1), 10.6), ring3(o(0), 50)], 'paint'); cut(body, Fy(rr(-10.4, 26, 9.4, 48.4, 1), -30, -23.25, 'paint', 0), Wx(rr(-12, 18.6, 13, 31.6, 1.4), 23.15, 30, 'paint', 0)); P = [bevel(body, .5, 3, 35)]
    lid = loft('lid', [ring3(o(-.6), 49.4), ring3(o(.7), 50.2), ring3(o(.7), 53.6), ring3(o(-.7), 55.4), ring3(o(-6, 3), 56), ring3(o(-12, 3), 55.7)], 'paint'); P.append(bevel(lid, .35, 2, 35))
    # labels lie in shallow frames, lit bars pressed below them
    P += [Fy(rr(-9.9, 26.5, 8.9, 47.9, .8), -23.5, -23, 'lamp', .06, 1), Wx(rr(-11.4, 19.2, 12.4, 31, 1.1), 23, 23.4, 'lamp', .06, 1)]
    P += [on_(rr(a-3.2, 11.6, a+3.2, 14.6, .5), 23.2, 23.9, 'paint', .3, 3) for on_ in (Wx, lambda q, a, b, *k: Fy(q, -b-.05, -a, *k)) for a in (-14.5, 14.5)]+[Fy(rr(a-7, 14.6, a+7, 40, 1.6), 23.1, 24.1, 'paint', .5, 4) for a in (-10.6, 10.6)]
    # four corner posts: angle section with a pressed tab over the joint of the lid and a flared head that the next container stands in
    for sx in (-1, 1):
        for sy in (-1, 1):
            c = lambda d, t: [(11.8, 23.5+d), (19.7, 23.5+d), (22.3+d*.7, 22.5+d*.7), (23.3+d, 19.8), (23.3+d, 12.4), (23.3+d-t, 12.4), (23.3+d-t, 19), (21+d-t*.8, 21.2+d-t*.8), (19, 23.5+d-t), (11.8, 23.5+d-t)]
            f = lambda q, z: [(sx*x, sy*y, z) for x, y in q][::sx*sy]; h = .0 if (sx, sy) != (1, -1) else -.35   # one head is bent in a little
            P.append(bevel(loft('post', [f(c(.9, 2), 43.4), f(c(1.1, 2.2), 44.4), f(c(1.1, 2.2), 55.4), f(c(0, 1.5), 56.6), f(c(h, 1.5), 67.2), f(c(1.3+h, 1.5), 68.8), f(c(1.3+h, 1.5), 71.3)], 'paint'), .3, 3, 28))
            P += [bolt((sx*x, sy*24.55, 46.6), (0, sy, 0), .75, .4, 'steel', 'hex') for x in (13.8, 18)]+[bolt((sx*24.35, sy*y, 46.6), (sx, 0, 0), .75, .4, 'steel', 'hex') for y in (14.4, 18.2)]
            P += [Hz([(sx*19.2+a, sy*17.5+b) for a, b in quad4((3.4, 5.1), 2)], .1, 9, 'frame', .4, 3), Hz([(sx*19.2+a, sy*17.5+b) for a, b in quad4((3.9, 5.6), 2.2)], -.3, 1.3, 'rubber', .4, 3)]
    # filling hatch held by eight clamps, folding grip, vent plug
    P += [lathe([(.01, 55.2), (9.4, 55.2), (9.4, 56.8), (8.6, 57.4), (8.6, 60.6), (8, 61.3), (6.2, 61.5), (5.6, 60.9), (.01, 60.9)], (0, .1, 0), Z, 'paint', .25, 96)]
    for i in range(8): P += moved([Hz(rr(7.6, -1.2, 10.4, 1.2, .5), 55.6, 61.8 if i != 3 else 61.2, 'frame', .35, 3), bolt((9.2, 0, 61.7 if i != 3 else 61.1), Z, .55, .4, 'steel', 'hex')], T(0, .1, 0) @ R(i*45+22.5, 'Z'))
    P += [bevel(loft('grip', [[(x, y, z) for x, y in rr(-a, -b, a, b, 1.4, 5)] for a, b, z in ((3.6, 1.9, 60.6), (3.4, 1.7, 62.6), (2.6, 1.2, 63.8))], 'frame'), .3, 3, 25)]+[bevel(cyl('pin', (-3.9, .1, 61.8), X, .5, 7.8, 24, 'steel'), .1, 1)]
    P += [lathe([(.01, 55), (2.7, 55), (2.7, 56.6), (2.1, 57.4), (.01, 57.4)], (15.4, 4.6, 0), Z, 'rubber', .3, 48), lathe([(.01, 57), (.9, 57), (.9, 57.9), (.01, 57.9)], (15.4, 4.6, 0), Z, 'steel', .2, 32)]
    # drain under the floor: valve body, pipe towards the side, lever and a cap on a chain eye
    P += [bevel(loft('sump', [[(x, y, z) for x, y in rr(-6, -13+d, 5, -1-d, 1.6)] for z, d in ((4, 1), (8.6, 0))], 'frame'), .4, 3, 30), lathe([(.01, -1), (2.2, -1), (2.2, 9), (2.9, 9), (2.9, 10.6), (2.2, 10.6), (2.2, 15), (3.1, 15), (3.1, 17.6), (2.5, 18.2), (.01, 18.2)], (4, -7, 5.4), X, 'steel', .25, 56), Hz(rr(12.4, -8.2, 14.6, -5.8, .6), 6.8, 8.6, 'steel', .2, 2), Hz(rr(12.8, -12.4, 14.2, -6.2, .6), 7.6, 8.3, 'accent', .25, 3)]
    return join('chem_crate1', flat(P))
def chem_ink(v, p, c):
    """the two labels: hazard chart on the front, delivery note on the side"""
    x, y, z = p.T; out = c.copy(); return out
def chem_lamps():
    """colours of the labels, box by box"""
    f = lambda x0, z0, x1, z1, col: ((x0, -24, z0), (x1, -23, z1), col, (0, 0, 0)); s = lambda y0, z0, y1, z1, col: ((23, y0, z0), (24, y1, z1), col, (0, 0, 0))
    out = [f(-9.3, 41.2, 8.3, 47.3, (176, 132, 48)), f(-9.3, 41.0, 8.3, 41.4, (26, 26, 28)), f(-9.3, 27.1, 8.3, 41.0, (170, 166, 152))]; n = 34
    for i in range(n):   # four triangles that meet in the middle, strip by strip
        z0 = 27.1+13.9*i/n; z1 = z0+13.9/n; k = abs((i+.5)/n-.5)*2; w = 8.8*k; out += [f(-9.3, z0, -.5-w, z1, (176, 140, 62)), f(-.5+w, z0, 8.3, z1, (66, 122, 132))]+([f(-.5-w, z0, -.5+w, z1, (168, 62, 54))] if i >= n/2 else [])
    out += [s(-10.8, 19.8, 11.8, 30.4, (30, 34, 52)), s(-10.5, 24, -1.3, 30.1, (176, 176, 184)), s(-10.5, 20.1, -1.3, 23.7, (176, 176, 184)), s(-1, 20.1, 11.5, 30.1, (176, 176, 184))]
    out += [s(.2, 28.6-i*1.02, .2+w, 29.1-i*1.02, (44, 46, 58)) for i, w in enumerate((9.6, 10.4, 7.2, 9.9, 4.6, 10.2, 8.4))]+[s(-9.4+i*.62, 25, -9.4+i*.62+w, 27, (24, 24, 28)) for i, w in enumerate((.3, .2, .4, .2, .2, .45, .3, .2, .4, .2, .3, .2))]
    return out+[s(-9.8, 20.8, -7, 23, (158, 54, 44)), s(-6.4, 20.8, -3.6, 23, (60, 96, 150))]
CHEM = [((-23.5, -23.5, 8), (23.5, 23.5, 56)), ((-10, -10, 56), (10, 10, 62))]+[((sx*(12 if sx > 0 else 24), sy*(12 if sy > 0 else 24), z0), (sx*(24 if sx > 0 else 12), sy*(24 if sy > 0 else 12), z1)) for sx in (-1, 1) for sy in (-1, 1) for z0, z1 in ((0, 8), (56, 71.3))]

# --- specimen pedestal ------------------------------------------------------------------------------------------------------------------------------------
def pedestal():
    L = lambda q, m, e=.2, n=128: lathe(q, (0, 0, 0), Z, m, e, n)
    P = [L([(.01, 0), (14.6, 0), (15.4, .8), (15.4, 2.6), (13.8, 4.6), (12.6, 7.2), (11.4, 8), (.01, 8)], 'frame', .3), L([(.01, 7), (7.4, 7), (7.4, 13), (.01, 13)], 'dark', .1)]
    P += [L([(.01, 11.4), (12.4, 11.4), (13.1, 12.2), (13.1, 13.4), (12.7, 14), (12.4, 20.6), (12.1, 20.9), (12.1, 21.6), (12.3, 21.9), (11.6, 27.6), (10, 31), (7.2, 33.6), (5.8, 34.6), (5.6, 37.8), (4.4, 39.6), (.01, 39.6)], 'paint', .25), L([(.01, 39), (4.1, 39), (4.1, 43.4), (.01, 43.4)], 'dark', .1), L([(3.6, 40.3), (4.7, 40.3), (4.7, 41.2), (3.6, 41.2)], 'steel', .2), L([(3.6, 41.9), (4.7, 41.9), (4.7, 42.8), (3.6, 42.8)], 'steel', .2)]
    P += [L([(.01, 43), (5.4, 43), (6, 43.8), (6.1, 46.7), (9.2, 47.1), (10, 47.8), (12.6, 53.8), (13.6, 55.2), (15.2, 56.4), (15.4, 57.4), (14.6, 58), (12.9, 58), (12.4, 57.4), (12.2, 56.6), (10.6, 56.4), (5.8, 52), (.01, 51.8)], 'paint', .2)]
    P += [L([(12, 56.8), (12.8, 56.8), (12.8, 59.4), (12, 59.4)], 'rubber', .2), L([(.01, 51.4), (4.6, 51.4), (4.6, 52.6), (3.8, 53.2), (.01, 53.2)], 'steel', .2, 64)]+[L([(6.2, 52), (7, 52), (7, 53.5), (6.2, 53.5)], 'dark', .15, 64)]
    for i in range(4):   # clamps that hold the glass, lock lugs between them
        P += moved([bevel(loft('clamp', [[(r0, -1.5, z), (r1, -1.5, z), (r1, 1.5, z), (r0, 1.5, z)] for r0, r1, z in ((12.9, 14.6, 53.6), (13, 16.4, 56.2), (12.6, 16.4, 59.2), (12.3, 14.4, 61.2))], 'frame'), .4, 3, 25), bolt((16.2, 0, 57.8), X, .7, .4, 'steel', 'hex')], R(i*90+12, 'Z'))
        P += moved([bevel(loft('lug', [[(10.6, -a, 49.4), (13.2, -a, 53), (13.2, a, 53), (10.6, a, 49.4)] if k else [(9.8, -a, 49.4), (12, -a, 53), (12, a, 53), (9.8, a, 49.4)] for k, a in ((0, 1.3), (1, 1))], 'dark'), .15, 2, 25), bolt((12.1, 0, 51.4), Vector((.86, 0, -.5)), .55, .5, 'steel', 'hex')], R(i*90+57, 'Z'))
    # three service hatches on the round body, upright pressings between them, small ports round the shoulder
    F_ = []; w = 2*math.pi*12.4/3
    for k in range(3):
        x = k*w; fr = Hz(soft_([(x-5, 1.4), (x+5, 1.4), (x+4.3, 13.6), (x-4.3, 13.6)], 1.2), -.2, .8, 'frame', 0); cut(fr, Hz(rr(x-3.4, 2.6, x+3.4, 6.6, .7), .2, 3, 'dark', 0), Hz(rr(x-3.2, 8.2, x+3.2, 12.6, .7), .2, 3, 'dark', 0)); F_.append(bevel(fr, .25, 3, 30))
        F_ += [Hz(ccw([(x+1.7*math.cos(a), 10.4+1.7*math.sin(a)) for a in np.linspace(0, 2*math.pi, 40, endpoint=False)]), .1, .8, 'steel', .2, 2), Hz(rr(x-.3, 9.2, x+.3, 11.6, .25), .7, 1.05, 'dark', .08, 1)]+[Hz([(x+a, 3.4), (x+a+.9, 3.4), (x+a+2, 5.8), (x+a+1.1, 5.8)], .1, .6, 'steel', .12, 2) for a in ((-2.4, 0) if k != 1 else (-2.4,))]
        F_ += [Hz(rr(x+w/2-a-1.5, 1.2, x+w/2-a+1.5, 12.6, 1.4), -.2, .55, 'paint', .35, 4) for a in (-2.4, 2.4)]
    P += wrap(moved(flat(F_), T(0, 0, 0)), [(12.7, 14), (12.3, 21), (11.6, 27.6)], 12.4, step=5)
    for i in range(6): P += [bolt((6.6*math.cos(i*math.pi/3+a), 6.6*math.sin(i*math.pi/3+a), 34.1+dz), Vector((math.cos(i*math.pi/3+a), math.sin(i*math.pi/3+a), 1)), .42, .16, 'dark', 'socket') for a, dz in ((-.13, 0), (.13, 0), (0, -.9))]
    # hoses that leave the body and run into the foot, no two of them alike
    for a, b, r in ((10, 34, .75), (52, 40, .75), (96, 128, .6), (150, 141, .75), (205, 236, .75), (262, 250, .6), (318, 342, .75)):
        q = lambda t, R_, z: (R_*math.cos(math.radians(t)), R_*math.sin(math.radians(t)), z); P.append(sweep(smooth([q(a, 9.6, 12.2), q(a, 9.8, 11), q((a+b)/2, 11.2, 9.6), q(b, 12.2, 8.2), q(b, 12.4, 6.4)], 24), r, 'rubber', n=14))
    for i in range(3): P += moved([bevel(loft('toe', [[(9, -2.6, z), (r, -2, z), (r, 2, z), (9, 2.6, z)] for r, z in ((15.8, 0), (15.8, 3), (13.6, 6.4), (12.6, 8.4))], 'frame'), .4, 3, 25), bolt((14.2, 0, 5.4), Vector((.8, 0, .6)), .7, .5, 'steel', 'hex')], R(i*120+70, 'Z'))
    return join('pj_case1', flat(P))
def case_glass(n=48):
    """the game's own glass, drawn on a rounder cylinder"""
    pr = [(11.9, 57.3), (11.9, 70), (11.9, 85.5), (11.55, 87.2), (10.6, 88.8), (9, 90), (6.4, 90.9), (3.2, 91.25), (.05, 91.3)]; out = []
    for (r0, z0), (r1, z1) in zip(pr, pr[1:]):
        for i in range(n): a, b = 2*math.pi*i/n, 2*math.pi*(i+1)/n; v0, v1 = (z0-57.3)/40, (z1-57.3)/40; out.append(('textures/phobos/case1_glass', (r0*math.cos(a), r0*math.sin(a), z0), (r0*math.cos(b), r0*math.sin(b), z0), (r1*math.cos(b), r1*math.sin(b), z1), (r1*math.cos(a), r1*math.sin(a), z1), (i*4/n, v0), ((i+1)*4/n, v0), ((i+1)*4/n, v1), (i*4/n, v1)))
    return out
CASE1 = [('column', [(r*math.cos(math.pi*k/4+.39), r*math.sin(math.pi*k/4+.39)) for k in range(8)], z0, z1) for r, z0, z1 in ((15, 0, 8), (12.8, 8, 34), (6, 34, 46), (15, 46, 60), (12.2, 60, 91))]

# --- fan with three blades --------------------------------------------------------------------------------------------------------------------------------
def big_fan():
    P = [lathe([(.01, -3.3), (6.6, -3.3), (7.6, -2.5), (7.6, 2.5), (6.6, 3.3), (.01, 3.3)], (0, 0, 0), Z, 'frame', .35, 96)]+[lathe([(.01, s*2.6), (3.4, s*2.6), (3.4, s*3.3), (.01, s*3.3)][::s], (0, 0, 0), Z, 'steel', .15, 48) for s in (-1, 1)]
    for i in range(3):
        rings = []; w = (0, .5, -.7)[i]   # tips are worn unevenly
        for r, h, t in ((12.4, 6.2, 1.1), (16, 8, 1.1), (19.4, 8.6, 1.05), (34, 8.3, .95), (50, 7.7, .85), (66, 6.8, .7), (73.4+w, 6.0, .55), (75+w, 4.4, .4), (75.8+w*.0, 2.8, .25)):
            a = math.radians(13*(1-(r-12)/64)+3); sec = [(h*c, t*(s*(1-.35*c))) for c, s in ((math.cos(b), math.sin(b)) for b in np.linspace(0, 2*math.pi, 28, endpoint=False))]; rings.append([(r, x*math.cos(a)-y*math.sin(a), x*math.sin(a)+y*math.cos(a)) for x, y in sec])
        blade = [bevel(loft('blade', rings, 'paint'), .08, 1, 40)]
        # clamp of two plates round the root, four bolts through it
        for s in (-1, 1): blade += [bevel(loft('clamp', [[(x, y, z) for x, y in [(5, -4.6), (9.6, -5.4), (13, -4.6), (18.8, -4.2), (18.8, 4.2), (13, 4.6), (9.6, 5.4), (5, 4.6)][::s]] for z in (s*.7, s*2.5)], 'frame'), .4, 3, 25)]+[bolt((x, y, s*2.4), (0, 0, s), .95, .65, 'steel', 'hex') for x, y in ((9.4, -3), (9.4, 3), (16.2, -2.4), (16.2, 2.4))]
        blade += [bolt((r, 0, .7), Z, 1, .35, 'steel', 'socket') for r in (24, 41)]
        P += moved(flat(blade), R(-90+i*120, 'Z'))
    return join('erebus4_fan', flat(P))
FAN3 = [('column', [(x*c-y*s, x*s+y*c) for x, y in ((0, -7), (75, -7), (75, 7), (0, 7))], -2.5, 2.5) for c, s in ((math.cos(a), math.sin(a)) for a in (-math.pi/2, math.pi/6, 5*math.pi/6))]

# --- crates that artifacts are shipped in -----------------------------------------------------------------------------------------------------------------
LEAF_ = [(-20.4, -21.3), (19.9, -21.3), (28.7, -15.3), (28.7, 32.9), (22.6, 38.7), (-23.1, 38.7), (-29.3, 32.9), (-29.3, -15.3)]
def hinge(y0, y1, x=-.9): return [bevel(cyl('knuckle', (x, y0+k*(y1-y0)/3+.1, -21.7), (0, 1, 0), 2.1, (y1-y0)/3-.2, 32, 'steel' if k == 1 else 'frame'), .25, 2) for k in range(3)]+[bevel(cyl('pin', (x, y0-.5, -21.7), (0, 1, 0), .9, y1-y0+1, 24, 'dark'), .2, 2)]
def door_leaf():
    """outside at x = -3.6, hinges along the foot"""
    P = []; d = Wx(LEAF_, -3.4, 0, 'paint', 0); cut(d, *[Wx(rr(y-6.4, z-.9, y+6.4, z+.9, .8), -9, -2.3, 'dark', 0) for y, z in ((-.3, 34.6), (-.3, -17.2))], Wx(soft_([(-16, -11), (15.6, -11), (20.6, -5), (20.6, 21), (13, 29.4), (-13.6, 29.4), (-21.2, 21), (-21.2, -5)], 2), -9, -2.9, 'paint', 0)); P.append(bevel(d, .5, 3, 25))
    # steel shoes on the corners, held by one bolt each, and the lock case with the small screen
    for y0, y1, y2, z0, z1, z2 in ((-29.3, -23.1, -17, 38.7, 32.9, 26), (28.7, 22.6, 16.6, 38.7, 32.9, 26), (-29.3, -20.4, -15.4, -21.3, -15.3, -9.6), (28.7, 19.9, 15, -21.3, -15.3, -9.6)):
        k = 1 if z0 > 0 else -1; g = 1 if y0 > 0 else -1; q = [(y0, z1), (y1, z0), (y2, z0), (y2, z0-k*2.6), (y1-g*1.6, z0-k*2.6), (y0-g*2.6, z1-k*2.4), (y0-g*2.6, z2), (y0, z2)]; P += [Wx(ccw([(y-g*.15, z-k*.15) for y, z in q]), -3.95, -.4, 'frame', .3, 3), bolt((-3.85, (y0+y1)/2-g*1.6, (z0+z1)/2-k*1.4), (-1, 0, 0), .7, .35, 'steel', 'socket')]
    b = Wx(rr(-9.4, 22.2, 9.1, 32, 1.4), -4.35, -1, 'frame', 0); cut(b, Wx(rr(-7.3, 24.1, 7.1, 30.1, .5), -9, -4.05, 'dark', 0)); P += [bevel(b, .35, 3, 30), Wx(rr(-7.4, 24, 7.2, 30.2, .4), -4.12, -3.4, 'screen', .04, 1)]
    P += [Wx(rr(-4.8, 14.4, 4.5, 18.6, 1), -4.5, -2, 'frame', .4, 3), Wx(rr(-3.4, 15.4, 3.1, 17.6, .9), -5, -4, 'steel', .35, 3)]+[Wx(rr(y-1.1, z, y+1.1, z+.8, .3), -4.5, -4.2, 'dark', .08) for y in (-6.6,) for z in (22.7,)]+[bolt((-4.3, y, 23.1), (-1, 0, 0), .25, .15, 'lamp', 'socket') for y in (5.4, 6.6)]
    P += [Wx([(-14, -12.4), (13.6, -12.4), (13.6, -13.6), (-14, -13.6)][::-1], -3.75, -3, 'steel', .15, 2)]
    # back: a frame of ribs that shows once the leaf lies on the ground
    P += [Wx(rr(y-1.2, -17, y+1.2, 34.5, .6), -.3, .1, 'frame', .15, 2) for y in (-14, 13.6)]+[Wx(rr(-26, z-1.2, 25.4, z+1.2, .6), -.4, .16, 'frame', .15, 2) for z in (-6, 22)]
    return P+hinge(-20.1, -12.3)+hinge(11.9, 19.6)
def crate_door(): return join('artifact_door', flat(door_leaf()))
def leaf_ink(v, p, c, dx=0):
    """stencil on the door: two pairs of stepped blocks and the letters between them"""
    x, y, z = p.T; u = np.abs(y+.3); w = np.abs(z-7.6); on = (x+dx < -2.6) & (x+dx > -3.5) & (((u > 14) & (u < 20) & (w > 9) & (w < 15.5)) | ((u > 6.6) & (u < 13) & (w > 9-(13-u)*.75) & (w < 15.5-(13-u)*.75))) & ~((u > 16.6) & (u < 17.4)); out = c.copy(); out[on] = (.40, .39, .36); return out
def closed_ink(v, p, c): return leaf_ink(v, p, c, 41.6)
def oct_(d, z, k=10.2): return [(x, y, z) for x, y in quad4((41.1+d, 41.1+d), k)]
def crate_shell(open_):
    skid = loft('skid', [oct_(-2, -40, 9.9), oct_(0, -37.7), oct_(0, -26.6), oct_(-2, -24, 9.9)], 'frame'); cut(skid, *[Fy(rr(x-6.4, -45, x+6.4, -33.6, 1.2), -60, 60, 'dark', 0) for x in (-17, 17)]); P = [bevel(skid, .6, 3, 25), loft('gap', [oct_(-2.6, -25, 9.6), oct_(-2.6, -20, 9.6)], 'dark')]
    b = loft('body', [oct_(0, -22), oct_(0, 39.6), oct_(-10.7, 50, 7.6)], 'paint'); C = []
    # lid: four ribs run from the corners to a lifting ring in the middle, between them the sheet lies deeper
    for i in range(4): C += moved([Hz(soft_([(-17.6, 22.4), (17.6, 22.4), (7.8, 10.6), (-7.8, 10.6)], 1.8), 48.9, 60, 'paint', 0)], R(i*90, 'Z'))
    for s in (-1, 1): C += [Fy(soft_([(-26, -14.5), (26, -14.5), (26, 32), (-26, 32)], 2), *sorted((s*40.3, s*50)), 'paint', 0)]
    if open_:
        C += [Wx(soft_([(-24, -13), (24, -13), (24, 30), (-24, 30)], 3), -60, -40.2, 'paint', 0), Wx(soft_([(-24.4, -17.5), (24.2, -17.5), (26.4, -15), (26.4, 32.8), (23.6, 35.1), (-23.8, 35.1), (-26.4, 32.8), (-26.4, -15)], 1), 34, 60, 'dark', 0), Hz(rr(-38, -31, 38, 31, 2), -19.4, 37.5, 'dark', 0)]
    cut(b, *C); P.append(bevel(b, .7, 3, 25))
    # ribs on the long sides, maker's plate, latch plate on the skid; steel shoes round the eight corners
    for s in (-1, 1): P += [Fy(rr(x-1.7, -15.6, x+1.7, 33, .6), *sorted((s*40, s*41.25)), 'paint', .45, 3) for x in ((-9, 11) if s < 0 else (0,))]
    P += [Fy(rr(-7.2, -11.6, 9.2, -3.6, .7), -41.9, -40, 'steel', .2, 2)]+[bolt((x, -41.8, z), (0, -1, 0), .4, .2, 'dark', 'socket') for x in (-6.2, 8.2) for z in (-10.6, -4.6)]+[Fy(rr(-24, -35, -13, -29.4, .8), -41.8, -40.6, 'dark', .3, 2), Fy(rr(-22, -33.8, -18.6, -30.6, .5), -42.5, -41.4, 'steel', .3, 3)]
    for i in range(4): P += moved([bevel(loft('shoe', [[(x, y, z) for x, y in ((41.4, 26.4), (41.4, 30.8), (30.8, 41.4), (26.4, 41.4), (26.4, 40.5), (30.5, 40.5), (40.5, 30.5), (40.5, 26.4))] for z in (z0, z1)], 'frame'), .25, 3, 25) for z0, z1 in ((-21, -13.4), (31.4, 38.8))]+[bolt((35.95, 35.95, z), (1, 1, 0), .9, .5, 'steel', 'hex') for z in (-17.2, 35.1)], R(i*90, 'Z'))
    P += [lathe([(5.4, 48), (8, 48), (8, 50.2), (7.2, 50.9), (6.2, 50.9), (5.4, 50.2)], (0, 0, 0), Z, 'frame', .25, 72), lathe([(.01, 47), (5.6, 47), (5.6, 48.6), (.01, 48.6)], (0, 0, 0), Z, 'dark', .1, 48), bevel(cyl('bar', (-6, 0, 49.6), X, .75, 12, 28, 'steel'), .1, 1)]
    for i in range(4): P += moved([bolt((x, y, 49.9), Z, .8, .5, 'steel', 'hex') for x, y in ((10.6, 10.6),)], R(i*90, 'Z'))
    return P
def crate_closed():
    P = crate_shell(False)+moved(flat(door_leaf()), T(-41.6, 0, 0)); q = [(y, z) for y, z in LEAF_]; d = Wx(q, 40.6, 44.4, 'frame', 0)
    # far side: a sheet with three columns of louvres
    L = []
    for k in range(7):
        for y in (-15.6, -.3, 15): cut(d, Wx(rr(y-6, -10.4+k*6.4, y+6, -8.2+k*6.4, .9), 43.2, 60, 'dark', 0)); L.append(bevel(loft('louvre', [[(x, yy, z) for yy in (y-6, y+6) for x, z in ()] or [(43, y-6, -8.3+k*6.4), (43, y+6, -8.3+k*6.4), (43, y+6, -7.2+k*6.4), (43, y-6, -7.2+k*6.4)], [(45, y-5.6, -9.3+k*6.4), (45, y+5.6, -9.3+k*6.4), (45, y+5.6, -8.7+k*6.4), (45, y-5.6, -8.7+k*6.4)]], 'frame'), .18, 2, 25))
    P += [bevel(d, .6, 3, 25)]+L+[bolt((44.3, y, z), X, .8, .45, 'steel', 'hex') for y, z in ((-25.6, 30), (25, 30), (-25.6, -12.6), (25, -12.6), (-25.6, 8.7), (25, 8.7))]+moved(flat(hinge(-20.1, -12.3)+hinge(11.9, 19.6)), T(43, 0, 0))
    return join('artifact_crate', flat(P))
def tablet(w, h, t, seed, carve=0):
    """broken slab of carved stone, flat on the ground, middle at 0"""
    rnd = random.Random(seed); q = []; c = [(-w, -h), (w, -h), (w, h), (-w, h)]; c[seed % 4] = (c[seed % 4][0]*.35, c[seed % 4][1]*.8)
    for a, b in zip(c, c[1:]+c[:1]): n = max(3, int(math.hypot(b[0]-a[0], b[1]-a[1])/2.2)); q += [(a[0]+(b[0]-a[0])*k/n+rnd.uniform(-.5, .5), a[1]+(b[1]-a[1])*k/n+rnd.uniform(-.5, .5)) for k in range(n)]
    o = loft('slab', [[(x*.97, y*.97, -t/2) for x, y in q], [(x+rnd.uniform(-.25, .25), y+rnd.uniform(-.25, .25), 0) for x, y in q], [(x*.96, y*.96, t/2) for x, y in q]], 'rubber'); C = []
    if carve:   # rings of a chart, rows of signs beside it
        cx, r = -w*.3, min(w, h)*.62
        for k in (1, .72, .4): C.append(lathe([(r*k-.45, t/2-.4), (r*k, t/2-.4), (r*k, t/2+2), (r*k-.45, t/2+2)], (cx, 0, 0), Z, 'rubber', 0, 48))
        C += [moved([Hz(rr(r*.44, -.22, r*.68, .22, .1), t/2-.35, t, 'rubber', 0)], T(cx, 0, 0) @ R(a*45+9, 'Z'))[0] for a in range(8)]
        C += [Hz(rr(x, y, x+rnd.choice((.7, 1.1, 1.6)), y+.5, .1), t/2-.3, t, 'rubber', 0) for y in np.arange(-h*.6, h*.6, 1.5) for x in np.arange(cx+r+1.4, w*.82, 2.1) if rnd.random() < .75]
        cut(o, *C)
    return bevel(o, .22, 2, 28)
def settle(piles, floor):
    """lets loose things fall one after the other until they lie on the floor or on each other, a hair deep so that no gap shows"""
    from mathutils.bvhtree import BVHTree
    trees = []; pts = []
    for o in flat(piles):
        V = [v.co.copy() for v in o.data.vertices]; F = [tuple(p.vertices) for p in o.data.polygons]; own = BVHTree.FromPolygons(V, F); fall = min(v.z for v in V)-floor
        for t, W in zip(trees, pts):
            for v in V: h = t.ray_cast(v+Vector((0, 0, 3)), Vector((0, 0, -1))); fall = min(fall, h[3]-3) if h[0] else fall
            for w in W: h = own.ray_cast(w-Vector((0, 0, 3)), Vector((0, 0, 1))); fall = min(fall, h[3]-3) if h[0] else fall
        d = Vector((0, 0, -fall-.12))
        for v in o.data.vertices: v.co += d
        V = [v+d for v in V]; trees.append(BVHTree.FromPolygons(V, F)); pts.append(V)
    return piles
def crate_opened():
    P = crate_shell(True); S = lambda w, h, t, seed, at, rot=(0, 0, 0), carve=0: moved([tablet(w, h, t, seed, carve)], T(*at) @ R(rot[2], 'Z') @ R(rot[1], 'Y') @ R(rot[0], 'X'))
    lay = [S(18, 16, 4.4, 3, (-16, 0, -17), (0, 0, 8)), S(24, 15, 4.4, 6, (-4, -4, -12.4), (2, 0, -12)), S(14, 9, 4.4, 9, (-8, 9, -7.4), (0, 2, 5), 1), S(14, 9, 4.4, 12, (0, -14, -7.5), (-2, 0, -8), 1), S(7, 8, 4.2, 5, (0, -9, -2.6), (0, 0, 14)), S(16, 14, 4.4, 8, (-2, 8, 1.4), (-14, -4, 10), 1), S(5, 8, 4.4, 10, (27, -9, -17), (0, 0, -7)), S(5, 6, 4.4, 2, (26, -9, -12.6), (0, 0, 12)), S(4, 3, 3.4, 4, (24, -8, -8.4), (0, 0, 30)), S(3.4, 3.4, 4, 7, (27, 7, -17), (0, 14, 20)), S(4, 4.4, 4, 11, (-33, 6, -17), (0, 0, 24))]
    settle(lay, -19.4)
    # three tall ones lean against the walls
    lay += [S(17, 22, 4.6, 14, (-20, -26.4, 3), (82, 0, 0), 1), S(15, 10, 4.6, 13, (20, -26.6, -9.4), (80, 0, 0), 1), S(9, 15.4, 4.6, 15, (26, 26.2, -4), (-79, 0, 0), 1)]
    for o in lay[-3:]: settle([o], -19.4)
    P += lay
    # torn packing: a strap that hangs over the sill and a wad of padding
    P += [sweep(smooth([(20, 14, -18.6), (28, 15, -18.2), (34, 17, -17.6), (39.6, 18, -16.6), (41.9, 18.4, -18.4), (42.3, 18.8, -24), (42.8, 19.4, -30)], 40), .42, 'dark', n=10)]
    return join('artifact_open', flat(P))
CRATE = [('column', quad4((39.1, 39.1), 9.9), -40, -23), ('column', quad4((41.1, 41.1), 10.2), -23, 40), ('column', quad4((35, 35), 9), 40, 50), ((-45.4, -29, -22), (-41, 29, 38.7)), ((41, -29, -22), (44.8, 29, 38.7))]
OPENED = [('column', quad4((39.1, 39.1), 9.9), -40, -23), ((-41, -30, -23), (41, 30, -17)), ((-41, -41, -23), (41, -31, 40)), ((-41, 31, -23), (41, 41, 40)), ((-41, -31, -17), (-38, 31, 40)), ((-38, -31, 37), (41, 31, 40)), ('column', quad4((35, 35), 9), 40, 50), ((-34, -20, -17), (22, 18, 0))]
DOOR1 = [((-4, -29.3, -15), (.1, 28.7, 38.7)), ((-3.2, -20.4, -24), (1.4, 19.9, -15))]
CLOSED_GUI = [('textures/common/entitygui', (-46.1, 7, 24.3), (-46.1, -7.2, 24.3), (-46.1, -7.2, 29.9), (-46.1, 7, 29.9))]
DOOR_GUI = [('textures/common/entitygui', (-4.5, 7, 24.3), (-4.5, -7.2, 24.3), (-4.5, -7.2, 29.9), (-4.5, 7, 29.9))]

# --- twin lamp under a ceiling ----------------------------------------------------------------------------------------------------------------------------
def twin_lamp():
    pl = lambda a, b, r, z: [(x, y, z) for x, y in rr(-a, -b, a, b, r, 5)]
    fr = Hz(rr(-19.8, -14.5, 19.8, 14.5, 2, 5), -5.4, -4.2, 'frame', 0); cut(fr, Hz(rr(-18, -12.7, 18, 12.7, 1.6, 5), -9, 0, 'frame', 0)); P = [bevel(fr, .3, 3, 30)]
    # hood: a tapered shell from the ceiling down, struts out to the frame
    P += [bevel(loft('hood', [pl(17.4, 9.6, 4.4, -4.6), pl(17.2, 9.4, 4.4, -2.8), pl(12.2, 6.8, 3.2, 9), pl(11.4, 6.2, 3, 10)], 'paint'), .4, 3, 30)]
    for sx in (-1, 1): P += [bevel(loft('strut', [[(sx*x, y-1.4, z), (sx*x, y+1.4, z), (sx*(x+1.6), y+1.4, z), (sx*(x+1.6), y-1.4, z)][::sx] for x, z in ((17.4, -5), (14.6, 2))], 'frame'), .25, 2, 25) for y in (0,)]
    for s in (-1, 1):   # sloping lamp shelves on both long sides, with bars across
        q = lambda k, d: [(-5.8+k*.0, s*15.2, -.5+d), (5.8, s*15.2, -.5+d), (9.8, s*9.4, -3.4+d), (-9.8, s*9.4, -3.4+d)][::-s]
        P += [bevel(loft('shelf', [q(0, .25), [(x*.6, s*12.9 if abs(y) > 12 else s*7, 9.9 if abs(y) > 12 else 9.9) for x, y, z in q(0, 0)]], 'paint'), .35, 3, 25), bevel(loft('tube', [q(0, -.35), q(0, .5)], 'lamp'), .12, 1)]
        for k in range(4): t = (k+.4)/3.9; y = s*(15.2-5.8*t); z = -.6-2.9*t; w = 5.9+4*t; P.append(bevel(cyl('bar', (-w, y, z-.15), X, .28, 2*w, 14, 'dark'), .05, 1))
        P += [sweep([(x*.62, s*15.3, -.6), (x, s*9.3, -3.6)], .32, 'dark', n=12) for x in (-3.4, 3.4)]
    for s in (-1, 1):   # the two round lamps: reflector rim, glass, four clips
        c = (s*7.7, 0, 0); P += [lathe([(5.7, -6.5), (6.7, -6.5), (7.3, -5.9), (7.3, -4), (5.7, -4)], c, Z, 'steel', .2, 72), lathe([(.01, -5.9), (3, -5.85), (5.9, -5.4), (5.9, -4.4), (.01, -4.4)], c, Z, 'lamp', .1, 72)]
        for i in range(4): P += moved([Hz(rr(3.7, -.45, 6.4, .45, .35), -6.75, -5.7, 'dark', .15, 2)], T(*c) @ R(i*90+(0 if s < 0 else 11), 'Z'))
        if s > 0: P += [bevel(cyl('louvre', (7.7-5.95*math.cos(math.asin(y/5.6)), y, -5.95), X, .13, 11.9*math.cos(math.asin(y/5.6)), 8, 'dark'), .02, 1) for y in np.linspace(-4.6, 4.6, 7)]
    P += [bolt((x, y, -5.3), (0, 0, -1), .7, .35, 'steel', 'hex') for x in (-18.9, 18.9) for y in (-13.6, 13.6)]+[Hz(rr(-1, -4.2, 1, 4.2, .8), -5.6, -4, 'frame', .3, 3)]
    P += [bolt((x, y, 9.9), Z, .6, .1, 'steel', 'hex') for x, y in ((-8.6, 0), (8.6, 0))]
    return join('spotlight', flat(P))
SPOT = [((-19.8, -14.5, -5.4), (19.8, 14.5, -4)), ('tapered', [(17.4, 9.6, -4), (11.4, 6.2, 10)])]

# --- stand of the flags -----------------------------------------------------------------------------------------------------------------------------------
def flagstand():
    P = [lathe([(.01, 0), (7.2, 0), (7.6, .4), (7.6, 5.4), (7.1, 6.3), (6.2, 6.9), (5.2, 6.9), (5.2, 6.4), (.01, 6.4)], (0, 0, 0), Z, 'paint', .15, 96), lathe([(5.3, 6.2), (6.0, 6.2), (6.0, 7.05), (5.3, 7.05)], (0, 0, 0), Z, 'lamp', .08, 96), lathe([(.01, 6), (3.6, 6), (3.6, 7.1), (3.2, 7.3), (1.3, 7.3), (1.1, 6.6), (.01, 6.6)], (0, 0, 0), Z, 'frame', .12, 64)]
    P += moved([Hz(rr(3.9, -.35, 5, .35, .3), 6.2, 6.65, 'dark', .1) for i in (0,)], R(0, 'Z'))
    for i in range(12): P += moved([Wx(rr(-.7, .8, .7, 4.9, .4), 7.3, 7.75, 'frame', .15, 2)], R(i*30+9, 'Z')) if i not in (7, 8) else []
    for i in range(3):
        S = lambda q, y0, y1, m, e=.2, s=2: Fy(ccw(q), y0, y1, m, e, s); L = []
        L += [S([(6, 0), (15.5, 0), (15.5, 3.6), (6, 3.2)], -2.9, 2.9, 'dark', .3), S([(6, 2.6), (15.8, 2.6), (15.8, 4.6), (12, 5.2), (6, 5.6)], -2.2, 2.2, 'paint', .3, 3)]
        body = S([(14, .1), (30, .1), (24.5, 7.4), (21.4, 7.4), (18.9, 5.1), (16.6, 5.1), (14.6, 3.6)], -2.9, 2.9, 'paint', 0); cut(body, *[S([(18, 1.4), (26.6, 1.4), (23.4, 5.2), (21.6, 5.2), (19.9, 3.4), (18, 3.4)], *sorted((s*2.3, s*9)), 'dark', 0) for s in (-1, 1)]); L.append(bevel(body, .35, 3, 25))
        for s in (-1, 1):   # cheek plates with a painted edge, round hub cap in the hollow
            y = lambda a, b: sorted((s*a, s*b)); L += [bevel(cyl('cap', (21.8, s*2.2, 2.9), (0, s, 0), 1.35, .7, 40, 'frame'), .2, 2), S([(21.6, 2.1), (22, 2.1), (22, 3.7), (21.6, 3.7)], *y(2.8, 3.05), 'dark', .06, 1)]
            edge = [(30, .1), (24.5, 7.4), (21.4, 7.4), (18.9, 5.1), (16.6, 5.1), (14.6, 3.6), (14, .1)]; L += [sweep([(a, s*2.85, b) for a, b in edge], .24, 'accent', n=10)]
            L += [bolt((a, s*2.85, b), (0, s, 0), .42, .22, 'steel', 'socket') for a, b in ((28, 1), (24, 6.3), (17.2, 4.1), (15.4, 1.2))[:4 if i or s > 0 else 3]]+[sweep([(7.4, s*2.0, 5.35), (12, s*2.0, 5), (15.4, s*2.0, 4.5)], .2, 'accent', n=8)]
        # tread bars down the slope of the foot
        L += [bevel(cyl('tread', (24.9+k*.95, -2.3, 6.95-k*1.26), (0, 1, 0), .32, 4.6, 16, 'frame'), .08, 1) for k in range(5)]+[bolt((22.9, 0, 7.35), Z, .8, .4, 'steel', 'hex')]
        P += moved(flat(L), R(60+i*120, 'Z'))
    # small display in the notch between two feet
    M = plane((-3.4, -5.9, 0), (.862, -.507, 0), Z); P += moved([Hz(rr(-2.5, 2.4, 2.5, 5.9, .5), -2.4, -.05, 'frame', .2, 3)], M); return join('flagstand', flat(P))
FLAG_GUI = [('textures/common/entitygui', (-5.13, -4.9, 3), (-1.73, -6.9, 3), (-1.73, -6.9, 5.4), (-5.13, -4.9, 5.4))]
STAND = [('column', [(7.4*math.cos(math.pi*k/4+.39), 7.4*math.sin(math.pi*k/4+.39)) for k in range(8)], 0, 7)]+[('column', [(x*c-y*s, x*s+y*c) for x, y in ((7, -3), (28, -3), (28, 3), (7, 3))], 0, 5) for c, s in ((.5, .866), (-1, 0), (.5, -.866))]

# --- printed sheet that hangs over the edge of a desk --------------------------------------------------------------------------------------------------------
PAPER = ((-.1, -9.2), (.815, .58), (-.58, .815), 10.8, 16.2)
def paper():
    (ox, oy), a, b, w, h = PAPER; bm = bmesh.new(); n, m = 30, 48; G = []
    for j in range(m+1):
        for i in range(n+1):
            u, t = w*i/n, h*j/m; x, y = ox+a[0]*u+b[0]*t, oy+a[1]*u+b[1]*t; z = .16+.10*math.sin(u*.9+t*.35)*math.sin(t*.42)*min(1, max(0, .4-y)); s = y-.6
            if s > 0: r = 4.2; g = min(s/r, .95); y = .6+r*math.sin(g)+max(0, s-r*.95)*math.cos(.95); z = z*(1-min(1, s))+.16*min(1, s)-r*(1-math.cos(g))-max(0, s-r*.95)*math.sin(.95)
            G.append((x, y, z))
    V = [[bm.verts.new((x, y, z+d)) for x, y, z in G] for d in (0, .09)]; at = lambda k, i, j: V[k][j*(n+1)+i]
    for j in range(m):
        for i in range(n): bm.faces.new((at(1, i, j), at(1, i+1, j), at(1, i+1, j+1), at(1, i, j+1))); bm.faces.new((at(0, i, j+1), at(0, i+1, j+1), at(0, i+1, j), at(0, i, j)))
    rim_ = [(i, 0) for i in range(n)]+[(n, j) for j in range(m)]+[(i, m) for i in range(n, 0, -1)]+[(0, j) for j in range(m, 0, -1)]
    for p, q in zip(rim_, rim_[1:]+rim_[:1]): bm.faces.new((at(0, *p), at(0, *q), at(1, *q), at(1, *p)))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces); return obj('paper4', bm, 'paint')
def paper_ink(v, p, c):
    """a report: heading, lines of small print and a drawing on a grey field"""
    (ox, oy), a, b, w, h = PAPER; x, y, z = p.T; y = np.where(y > .6, .6+np.where(z < -1.6, 4.0-(z+1.6)*1.23, np.sqrt(np.clip((.16-z)*8.4, 0, None))), y); u = (x-ox)*a[0]+(y-oy)*a[1]; t = (x-ox)*b[0]+(y-oy)*b[1]; out = c.copy(); r = np.floor(t/.21); wd = np.floor(u/.33)
    rnd = np.modf(np.abs(np.sin(r*12.9+wd*78.2)*437.5))[0]; end = np.modf(np.abs(np.sin(r*3.7)*91.3))[0]*4+4; body = (t > 11.6) & (t < 14.2) & (u > 1.4) & (u < end) & (np.modf(t/.21)[0] < .5) & (rnd > .2); head = (t > 14.6) & (t < 15) & (u > 1.4) & (u < 5) & (rnd > .1)
    f = (u > 1.2) & (u < 9.4) & (t > 1.6) & (t < 11); out[f] = (.32, .32, .31); d = np.hypot(u-5.2, t-5.6); dr = f & ((np.abs(d-1.1) < .06) | (np.abs(d-2.5) < .07) | (np.abs(d-3.6) < .05) | ((np.abs(np.modf(np.arctan2(t-5.6, u-5.2)*8/np.pi+40)[0]-.5) < .03) & (d > 1.1) & (d < 3.6)) | ((np.abs(t-9.9) < .05) & (u < 7)) | ((np.abs(t-9.5) < .05) & (u < 5.4)))
    out[body | head | dr] = (.03, .03, .035); return out

# --- wall monitor with speaker ------------------------------------------------------------------------------------------------------------------------------
def wall_monitor():
    y_ = lambda q, y, k=1: [(x*k, y, z) for x, z in q]; P = [Fy(soft_([(-9.6, -16.6), (-4.6, -19), (4.6, -19), (9.6, -16.6), (9.8, 17), (8.6, 18), (-8.6, 18), (-9.8, 17)], 1.4), -1.2, 0, 'frame', .3, 3)]
    # case of the display, a bezel that leans over the glass, cooling ribs on both cheeks
    c = loft('case', [y_(rr(-9.6, 1.6, 9.6, 18.2, 1.6, 5), -.6), y_(rr(-9.6, 2.4, 9.6, 18.3, 1.6, 5), -3.4), y_(rr(-9.3, 3.3, 9.3, 18, 1.4, 5), -6.6), y_(rr(-9.1, 3.5, 9.1, 17.9, 1.3, 5), -7)], 'paint'); cut(c, Fy(rr(-8.35, 4.2, 8.35, 17, .7, 5), -12, -6.05, 'dark', 0)); P += [bevel(c, .3, 3, 28), Fy(rr(-8.5, 4, 8.5, 17.2, .7), -6.1, -5.4, 'screen', .04, 1)]
    P += [Fy(rr(-8.9, 17.2, 8.9, 18.4, .5), -8, -4, 'paint', .35, 3)]
    for s in (-1, 1): P += [Wx(rr(-3.6, 5.8, -1.0, 16, .7), *sorted((s*9.2, s*10.1)), 'frame', .3, 3)]+[Wx(rr(-3.2, 6.6+k*1.25, -1.4, 7.1+k*1.25, .22), *sorted((s*9.8, s*10.4)), 'dark', .1, 2) for k in range(7)]
    # neck: ball joint, two signal lamps under a visor, voice pickup in front
    P += [Fy(rr(-6.4, -2.4, 6.4, 3, 1.6), -5.6, -.6, 'dark', .5, 3), bevel(loft('visor', [y_([(-6.2, .4), (6.2, .4), (5.6, 2.9), (-5.6, 2.9)], -5), y_([(-4.4, .3), (4.4, .3), (3.9, 2.2), (-3.9, 2.2)], -9.2)], 'paint'), .4, 3, 25)]
    P += [lathe([(.01, 8.4), (.55, 8.4), (.55, 9.7), (.35, 10), (.01, 10)], (x, 0, 1.25), (0, -1, 0), 'lamp', .1, 32) for x in (-1.5, 1.5)]+[lathe([(.6, 8.6), (1, 8.6), (1, 9.5), (.6, 9.5)], (x, 0, 1.25), (0, -1, 0), 'steel', .1, 32) for x in (-1.5, 1.5)]
    P += [lathe([(.01, 3), (2.4, 3), (2.7, 4), (2.7, 9.8), (2.3, 10.4), (2.3, 11.6), (1.8, 12.1), (1.6, 11.4), (.01, 11.4)], (0, 0, -1.7), Vector((0, -1, -.06)), 'frame', .2, 64), lathe([(2.4, 6), (2.95, 6), (2.95, 7), (2.4, 7)], (0, 0, -1.7), Vector((0, -1, -.06)), 'rubber', .15, 64)]
    # lower case: slanted face with the speaker, key pad on the right cheek, terminal box with two plugs below
    lo = loft('lower', [y_(soft_([(-9.7, -13), (-8.4, -16.8), (8.4, -16.8), (9.7, -13), (9.7, -5), (8.6, -3), (-8.6, -3), (-9.7, -5)], 1), -.6), y_(soft_([(-9.2, -12.4), (-7.6, -15.8), (7.6, -15.8), (9.2, -12.4), (9.2, -5.4), (8, -3.6), (-8, -3.6), (-9.2, -5.4)], 1), -5), y_(soft_([(-7.4, -12), (-6, -14.6), (6, -14.6), (7.4, -12), (7.4, -6), (6.4, -4.6), (-6.4, -4.6), (-7.4, -6)], 1), -7.6)], 'paint'); cut(lo, lathe([(.01, 7.1), (3.9, 7.1), (3.9, 12), (.01, 12)], (-1.4, 0, -9.7), (0, -1, 0), 'dark', 0, 72)); P.append(bevel(lo, .35, 3, 28))
    P += [lathe([(3.5, 6.6), (4.3, 6.6), (4.5, 7.4), (4.3, 8.1), (3.7, 8.1), (3.5, 7.7)], (-1.4, 0, -9.7), (0, -1, 0), 'steel', .15, 72)]+[Fy(rr(-1.4-3.6*math.cos(math.asin(z/3.8)), -9.7+z-.22, -1.4+3.6*math.cos(math.asin(z/3.8)), -9.7+z+.22, .2), -7.7, -7.0, 'frame', .12, 2) for z in np.linspace(-3, 3, 7)]
    P += [lathe([(.01, 7), (.7, 7), (.7, 8.1), (.5, 8.4), (.01, 8.4)], (4.9, 0, z), (0, -1, 0), 'dark' if k else 'accent', .12, 36) for k, z in enumerate((-7, -9.4, -11.8))]
    P += [Wx(rr(-4.8, -13, -1.2, -5.4, .6), 9, 10, 'frame', .25, 3)]+[Wx(rr(-4.2+k*.95, -8.2-j*1.05, -3.5+k*.95, -7.5-j*1.05, .15), 9.9, 10.25, 'steel', .08, 2) for k in range(3) for j in range(4)]+[Wx(rr(-4.2, -7, -1.7, -6, .2), 9.9, 10.12, 'screen', .04, 1)]
    P += [bevel(loft('box', [y_(rr(-4.6, -20, 4.6, -15.6, .9), -.4), y_(rr(-4.2, -19.2, 4.2, -15.6, .9), -4.6)], 'frame'), .3, 3, 28)]+[lathe([(.01, 0), (r, 0), (r, 1.4), (r*.75, 1.7), (.01, 1.7)], (x, -2.6, -19.3), (0, 0, -1), 'rubber', .15, 32) for x, r in ((-2, 1.1), (1.6, .8))]
    P += [bolt((x, -1.1, z), (0, -1, 0), .45, .3, 'steel', 'hex') for x, z in ((-8.9, 1), (8.9, 1), (-6.4, -17.4), (6.4, -17.4))]
    return join('wallmonitor1', flat(P))
MON_GUI = [('textures/common/entitygui', (-8.4, -6.4, 4.3), (8.2, -6.4, 4.3), (8.2, -6.1, 16.9), (-8.4, -6.1, 16.9))]
MON = [((-10.2, -7.5, 1.6), (10.2, 0, 18.3)), ((-9.7, -7.6, -17), (10.2, 0, 1.6)), ((-2.9, -12, -4.6), (2.9, -7.6, 2)), ((-4.6, -4.6, -21), (4.6, 0, -17))]
