# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Half round tunnels of Erebus: thirteen fat pipes, every 15 degrees, that run along a riveted shell and bend at its mouth.
Four pipes with their strip of shell are modelled and painted; three turned copies and the first pipe once more make the whole."""
from ropeway import *

AXIS = -224.0; STEP = 15.0
PA = [(-208, 112), (-146.5, 116.5), (-141, 208), (0, 208)]; SA = [(-208, 128), (-177.2, 131), (-163, 155), (-157, 197), (-148, 212), (-112, 224), (0, 224)]
PD = [(0, 208), (175.4, 208), (176, 368)]; SD = [(0, 224), (122.1, 225.1), (156.3, 239), (161, 269.7), (160, 368)]
fine = lambda q, r=9, n=4: [Vector((x, 0, z)) for x, _, z in bent([(x, 0, r_) for x, r_ in q], r, n)]
def spot(path, s):
    """point and direction at a length along the path; below zero it counts from the end"""
    L = [0]
    for a, b in zip(path, path[1:]): L.append(L[-1]+(b-a).length)
    s = s if s >= 0 else L[-1]+s; i = max(0, min(len(path)-2, next((k for k in range(len(path)-1) if L[k+1] >= s), len(path)-2))); d = (path[i+1]-path[i]).normalized(); return path[i]+d*(s-L[i]), d
def pipe(path, kind, marks, m):
    """one pipe; marks: (place along it, what sits there)"""
    P = [sweep(path, 15.4, m, n=26)]
    for s, what in marks:
        p, d = spot(path, s); r = lambda q, mat, e=.3, n=32: lathe(q, p, d, mat, e, n)
        if what == 'holes':   # wide sleeve with two rows of round holes and a lip
            o = r([(15, -11), (17, -11), (17, 11), (15, 11)], 'accent', .5); M = d.to_track_quat('X', 'Z').to_matrix().to_4x4(); c = []
            for k in range(18):
                a = (k+.5*(k % 2))*2*math.pi/18; v = M @ Vector((0, math.cos(a), math.sin(a))); c.append(cyl('c', p+d*(3.2 if k % 2 else -3.2)+v*16.35, v, 1.35, 3, 9, 'dark'))
            cut(o, *c); P += [o, r([(15, 11.6), (17.8, 11.6), (17.8, 14.6), (15, 14.6)], m, .6)]
        elif what == 'band': P += [r([(15, -4.6), (16.9, -4.6), (16.9, 4.6), (15, 4.6)], 'accent', .6)]+[r([(15, t-.7), (17.4, t-.7), (17.4, t+.7), (15, t+.7)], m, .3) for t in (-5.6, 5.6)]
        elif what == 'clamp':
            q = Vector((0, 1, 0)); P += [r([(15, -2.2), (16.6, -2.2), (16.6, 2.2), (15, 2.2)], 'steel', .4)]+[bolt(p+q*s*16.3+d*t, q*s, .9, .6, 'steel', 'hex') for s in (-1, 1) for t in (0,)]
        elif what == 'weld': P += [r([(15, -.8), (15.9, -.5), (16, .5), (15, .8)], m, .2, 40)]
    return P
def strip(shell, path, cuts, bolts):
    """15 degrees of shell behind one pipe: plates with open joints; cuts: (from, to, slot) as shares of the section's length"""
    q = fine(shell); L = [0]
    for a, b in zip(q, q[1:]): L.append(L[-1]+(b-a).length)
    away = lambda p: (p-min((spot(path, s)[0] for s in np.linspace(0, sum((b-a).length for a, b in zip(path, path[1:]))-.01, 120)), key=lambda v: (v-p).length)).normalized(); P = []
    def plate_(s0, s1, a0, a1, d0, d1, m, e, n=5):
        z = sorted({s0, s1, *[s for s in L if s0+1 < s < s1-1]}); f = [spot(q, s)[0] for s in z]; o = [away(p) for p in f]; sec = [p+v*d0 for p, v in zip(f, o)]+[p+v*d1 for p, v in zip(f, o)][::-1]
        x = loft('shell', [[tuple(R(a, 'X') @ v) for v in sec] for a in np.linspace(a0, a1, n)], m); bm = bmesh.new(); bm.from_mesh(x.data); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(x.data); bm.free(); return bevel(x, e, 2, 30) if e else x
    for a, b, m in cuts: P.append(plate_(a*L[-1]+(.6 if a else 0), b*L[-1]-(.6 if b < 1 else 0), -7.3, 7.3, 0, 2.6, m, .5))
    P += [plate_(0, L[-1], 6.7, 8.3, 2.7, 4, 'dark', 0, 2)]+[plate_(b*L[-1]-2, b*L[-1]+2, -7.4, 7.4, 2.7, 4, 'dark', 0, 3) for _, b, _ in cuts[:-1]]
    for s in bolts:
        p, d = spot(q, s*L[-1]); n = -away(p); P += [moved(bolt(p, n, 1, .6, 'steel', 'hex'), R(t*6.3, 'X')) for t in (-1, 1)]
    return P
def flange(x):
    """square plate where the pipe enters the wall"""
    o = Wx(rr(-24, 200, 24, 248, 1.5, 3), x-2.4, x, 'frame', 0); return [bevel(o, .5, 2, 30), lathe([(15, -3.4), (20.6, -3.4), (21.6, -2.6), (21.6, .2), (20.6, 1), (15, 1)], (x, 0, 224), X, 'frame', .4, 32)]+[bolt((x, y, 224+z), X, 1.3, .8, 'steel', 'hex') for y in (-20.4, 20.4) for z in (-20.4, 20.4)]
BEND = {'erebus_pipes1a': 44, 'erebus_pipes1d': 66}
def tunnel(name, path, shell, cuts, bolts, marks, mouth):
    p = fine(path, BEND[name], 9); P = []
    for k in range(4): P += moved(flat(pipe(p, k, marks[k], 'paint' if k % 2 == 0 else 'frame')+strip(shell, p, cuts, bolts)+flange(mouth)), T(0, 0, AXIS) @ R(-90+k*STEP, 'X'))
    return join(name, flat(P))
def tunnel_a(): return tunnel('erebus_pipes1a', PA, SA, [(0, .19, 'paint'), (.19, .335, 'accent'), (.335, .68, 'paint'), (.68, 1, 'paint')], (.02, .36, .655, .705, .98), [[(22, 'holes'), (92, 'weld'), (175, 'band'), (226, 'clamp')], [(22, 'holes'), (84, 'clamp'), (160, 'weld'), (232, 'band')], [(30, 'band'), (96, 'weld'), (150, 'clamp'), (214, 'holes')], [(22, 'holes'), (88, 'weld'), (188, 'clamp')]], -.2)
def tunnel_d(): return tunnel('erebus_pipes1d', PD, SD, [(0, .4, 'paint'), (.4, .64, 'paint'), (.64, 1, 'paint')], (.02, .385, .42, .66, .98), [[(34, 'band'), (108, 'clamp'), (196, 'weld'), (240, 'holes')], [(34, 'holes'), (120, 'weld'), (206, 'clamp')], [(34, 'band'), (90, 'weld'), (204, 'band')], [(46, 'clamp'), (118, 'weld'), (226, 'holes')]], 2.6)
def turned_(surfs):
    out = []
    for m, P, N, U, F in surfs:
        P, N, F = (np.asarray(v) for v in (P, N, F)); A = []; c0 = P-np.array([0, 0, AXIS]); ang = np.degrees(np.arctan2(-c0[:, 1], c0[:, 2]))
        for k in range(4):
            a = math.radians(60*k); r = np.array([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]]); p, n = c0 @ r.T+np.array([0, 0, AXIS]), N @ r.T; f = F
            if k == 3: f = f[(P[:, 1][f] > 0).all(1) & ((np.degrees(np.arctan2(P[:, 2]-AXIS, P[:, 1]))[f]).max(1) < 8.4)]   # only the first pipe once more
            f = f[(p[:, 2][f] > -250).any(1)]; A.append((p, n, U, f+k*len(P)))
        out.append((m, *(np.concatenate([x[j] for x in A]) for j in range(4))))
    return out
def solids_(rings):
    out = []
    for k in range(12):
        a, b = (math.radians(-90+k*STEP), math.radians(-75+k*STEP)); at = lambda r, t: (math.sin(t)*r, AXIS+math.cos(t)*r)
        out += [(ccw([at(r0, a), at(r1, a), at(r1, b), at(r0, b)]), x0, x1) for x0, x1, r0, r1 in rings]
    return out
def row_a(out): return turned_(out), solids_([(-208, -176, 98, 132), (-178, -146, 112, 166), (-160, -140, 150, 212), (-146, 0, 194, 227)])
def row_d(out): return turned_(out), solids_([(0, 130, 194, 228), (126, 164, 200, 250), (156, 190, 232, 368)])
def shell_paint(p, c):
    """olive for the shell, the slot's own brown for the pipes"""
    from skin import lin
    r = np.hypot(p[:, 1], p[:, 2]-AXIS); a = np.degrees(np.arctan2(p[:, 1], p[:, 2]-AXIS)); a = np.radians(a-np.round(a/STEP)*STEP); side, up = r*np.sin(a), r*np.cos(a); path = PA if p[:, 0].min() < -20 or p[:, 0].max() < 5 else PD
    q = np.array([(v.x, v.z) for v in fine(path, 44 if path is PA else 66, 9)]); d = np.full(len(p), 1e9)
    for (x0, z0), (x1, z1) in zip(q, q[1:]): t = np.clip(((p[:, 0]-x0)*(x1-x0)+(up-z0)*(z1-z0))/((x1-x0)**2+(z1-z0)**2), 0, 1); d = np.minimum(d, np.hypot(p[:, 0]-x0-t*(x1-x0), up-z0-t*(z1-z0)))
    c[np.hypot(d, side) > 18.3] = lin(84, 80, 54); return c
