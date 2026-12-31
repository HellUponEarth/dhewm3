# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Animated props that are the same thing as a finished one: puts the finished model on the skeleton of the game's own.
  D3R_GAME="D:/GOGGames/DOOM 3" python3 moving.py OUT FINISHED... [--only name...]
OUT gets the .md5mesh files. FINISHED are folders with finished props (models/...); later ones win. The pictures are those of the finished prop, nothing is painted.

Each row says where the finished model sits in the resting pose: turned by R, scaled by k, moved by t. The numbers come from matching the
game's static model with its animated one. A loose part of the model then follows the joint that moves the nearest part of the game's model."""
import os, shutil, sys
import glob, re
import numpy as np
from scipy.spatial import cKDTree
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), 'monster')]
import game, lwo

ONE = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]; I = 'models/items/'; F = 'models/mapobjects/filler/'; T = 'models/mapobjects/teleporterxl/teleporterxl_arms.lwo'
DOORS = 'models/mapobjects/doors/'
def plates():
    """eight plates of the folding bridge in Phobos 2, each turned a little further round the hub; their struts come down from 60 units above"""
    P = 'models/mapobjects/phobos/bridge/d3r_bridge_plate.lwo'; rows = []
    for i, (x, y) in enumerate(((-814.4661, 143.4971), (-785.9029, 287.0941), (-729.8741, 422.3595), (-648.533, 544.0951), (-545.0054, 647.6227), (-423.2697, 728.9639), (-288.0044, 784.9926), (-143.4074, 813.5558))):
        a = -(2*i+1)*np.pi/32; c, s = np.cos(a), np.sin(a); O = np.array((x, y, 0)); R = [[c, 0, s], [s, 0, -c], [0, 1, 0]]
        rows += [(P, R, O, 1, lambda p: p[:, 2] < 30), (P, R, O-np.array(R)@(0, 0, 60), 1, lambda p: p[:, 2] > 30)]
    return rows
# animated model: ([(finished model, R, t, k, test on the finished model's points or None)], names of the game's surfaces that stay)
MODELS = {
    'md5/environments/phobos/bridge': (plates(), ()),
    'md5/environments/pcellgen/pcellgen': ([('models/mapobjects/phobos/d3r_cellgen_duo.lwo', ONE, (0, 0, 0), 1, None)], ()),
    'md5/environments/pcellgen_single/pcellgen_single': ([('models/mapobjects/phobos/d3r_cellgen_solo.lwo', ONE, (0, 0, 0), 1, lambda p: p[:, 0] < 60), ('models/mapobjects/phobos/d3r_cellgen_solo.lwo', ONE, (-100, 0, 0), 1, lambda p: p[:, 0] > 60)], ()),
    'md5/environments/doorframe': ([(DOORS+'mcitydoor.lwo', [[0, -1, 0], [1, 0, 0], [0, 0, 1]], (4, 1760, 0), 1, None), (DOORS+'mcitydoorframegui.lwo', [[0, -1, 0], [1, 0, 0], [0, 0, 1]], (4, 1760, 0), 1, None)], ()),
    'md5/environments/impdoorbreak': ([(DOORS+'mcitydoor2r.lwo', [[-.99939, -.00152, .03491], [.00152, -1, 0], [.03491, 0, .99939]], (363, 275, -6), 1, None), (DOORS+'mcitydoor2l.lwo', [[-.99619, 0, -.08716], [0, -1, 0], [-.08716, 0, .99619]], (368, 274, -6), 1, None)], ()),
    'md5/phobos2/tram': ([('models/mapobjects/cargo_lift/cargo_lift_lo.lwo', [[0, -.9999, .01428], [.9999, .0002, .01425], [-.01425, .01428, .9998]], (-680.9975, 1.0195, 47.2328), 1, None)], ()),
    'md5/props/foamcup': ([(F+'foamcup.lwo', [[-.83906, -.10168, .53446], [-.20595, -.8499, -.48502], [.50356, -.51703, .69218]], (-2.354, -3.5687, -.0088), 1, None)], ()),
    'md5/props/adrenaline': ([(I+'powerups/adrenalin_world.lwo', [[.42862, .40974, .80523], [.89207, -.05072, -.44904], [-.14315, .91079, -.38726]], (-2.2429, -3.7092, 5.1911), .72041, None)], ()),
    'md5/props/wrench': ([(F+'monkeywrench.lwo', [[-.99619, .08724, -.00084], [-.08725, -.9961, .01281], [.00028, .01284, .99992]], (-2.3238, -3.4085, 7.1732), .99973, None)], ()),
    'md5/props/leftflashlight': ([(I+'flashlight/flashlight2_world.lwo', [[-.93152, -.21627, .29238], [.2959, .01667, .95507], [-.21143, .97619, .04846]], (1.7637, -4.3056, 3.8926), .9146, None)], ('flare', 'beam', 'bulb')),
    'md5/items/flashlight_world/worldflashlight': ([(I+'flashlight/flashlight2_world.lwo', [[.99535, .01678, -.09482], [.09455, .01621, .99539], [.01824, -.99973, .01455]], (.7422, 3.228, -3.8387), .99967, None)], ('flare', 'beam', 'bulb')),
    'md5/items/bfgcase/bfgcase': ([(I+'bfg_case/bfg_case.lwo', [[1, 0, 0], [0, .0016, 1], [0, -1, .0016]], (.7884, -5.7884, 14.8294), .63998, None)], ()),
    'md5/items/turret1/turret': ([('models/mapobjects/turrets/ceilingturret1a.lwo', [[-1, 0, 0], [0, -.99995, .01045], [0, .01045, .99995]], (-1.9508, .0174, -16.2477), .99968, None), ('models/mapobjects/turrets/ceilingturret1b.lwo', ONE, (0, 0, -15.3072), 1, None)], ('mflash',)),
    'md5/props/machinegun': ([('models/weapons/machinegun/w_machinegun.lwo', [[.4652, .78558, .40799], [-.88466, .42883, .183], [-.03119, -.44606, .89446]], (-5.4237, -5.5045, -1.2252), 1, None)], ('mflash',)),
    'md5/props/pistol': ([('models/weapons/pistol/w_pistol.lwo', [[-.42666, .82641, .36743], [-.7925, -.53738, .28839], [.43578, -.16815, .88421]], (-4.7903, -7.3785, -.2806), 1, None)], ()),
    'md5/props/metal_lounge_chair': ([('models/mapobjects/chairs/kitchenchair/kitchenchair.lwo', [[1, -.00038, .00016], [-.00015, .02433, .9997], [-.00038, -.9997, .02433]], (-.0051, -3.3751, -2.476), .99722, None)], ()),
    'md5/environments/swinglight_round': ([('models/mapobjects/swinglights/saucerlamp/saucerlamp.lwo', ONE, (0, 0, 0), 1, None)], ('tecpipebraid',)),
    'md5/environments/airlockdoor': ([('models/mapobjects/doors/airlockdoor/separates/d3r_airgear.lwo', ONE, (0, 0, 0), 1, None)], ()),
    'md5/environments/env_swinglight_sl64': ([('models/mapobjects/swinglights/d3r_swinghood.lwo', ONE, (0, 0, None), 1, None)], ()),
    'md5/environments/env_swinglight_sl128': ([('models/mapobjects/swinglights/d3r_swinghood.lwo', ONE, (0, 0, None), 1, None)], ()),
    'md5/environments/crane': ([('models/mapobjects/crane/d3r_claw.lwo', ONE, (0, 0, 158), 1, None)], ()),
    'md5/environments/env_xianbutton_1': ([('models/mapobjects/crane/d3r_pendant.lwo', ONE, (0, 0, 0), 1, None)], ()),
    'md5/environments/platform': ([('models/mapobjects/crane/d3r_load_beams.lwo', ONE, (0, 0, 0), 1, None)], ()),
    'md5/environments/mcuplatform': ([('models/mapobjects/crane/d3r_load_mixed.lwo', ONE, (0, 0, 0), 1, None)], ()),
    'md5/cinematics/delta2a/teleporter': ([('models/mapobjects/teleporterog/teleshoulder.lwo', ONE, (0, 0, 0), 1, None),
        (T, [[-.86678, -.18773, -.46201], [.28, -.94983, -.13935], [-.41267, -.25015, .87586]], (23.5547, 327.3378, -4.7563), .59172, lambda p: p[:, 0] > 0),
        (T, [[.86678, .18773, .46201], [.27983, -.94993, -.139], [.41278, .24977, -.87592]], (-23.7501, 327.3335, 16.8869), .59172, lambda p: p[:, 0] > 0)], ()),
    'md5/cinematics/delta4/hkintro_teleporter': ([(T, [[.99822, -.05644, -.0191], [.05694, .99802, .02665], [.01756, -.02769, .99946]], (29.2586, -366.6546, 41.8178), 1, lambda p: p[:, 0] > 0), (T, ONE, (0, -353.6465, 31.9995), 1, lambda p: p[:, 0] < 0)], ()),
    'md5/environments/railing': ([], ()),
}
SOFT = {'md5/environments/doorframe': 7}   # bends: longest edge
TORN = {'md5/environments/impdoorbreak': {   # breaks to pieces: y of the middle of each leaf and the joints of its pieces, the leaves overlap at the seam
    'mcitydoor2r': (275, ('leftdoor', 'ld_upright', 'ld_upright1', 'ldloright', 'ldmidright')), 'mcitydoor2l': (274, ('rightdoor', 'guiflares', 'rd_lowright', 'rdupleft', 'rdupright'))}}
SAME = {'md5/environments/storagecabinet2': 'md5/environments/storagecabinet'}   # same skeleton and shape as a finished animated model: gets a copy
# animated model: thickness of the cable that is made new, the last joint it reaches
CABLES = {'md5/environments/env_swinglight_sl64': (.55, 4), 'md5/environments/env_swinglight_sl128': (.55, 7), 'md5/environments/crane': (2.1, 5), 'md5/environments/env_xianbutton_1': (.72, 5), 'md5/environments/platform': (.75, 3), 'md5/environments/mcuplatform': (.75, 3)}
SLINGS = {'md5/environments/platform': ('chainmid', 'pyramidtop'), 'md5/environments/mcuplatform': ('chainmid', 'girders')}   # wires that hang between two joints: parts over 100 high

def lone(P, tri):
    """number of the loose part each triangle belongs to"""
    _, w = np.unique(np.round(P*200).astype('i8'), axis=0, return_inverse=True); w = w.ravel()[tri]; up = np.arange(w.max()+1)
    while True:   # every point takes the lowest number among its neighbours until nothing changes
        low = up[w].min(1); new = up.copy(); np.minimum.at(new, w.ravel(), np.repeat(low, 3)); new = new[new]
        if (new == up).all(): return up[w[:, 0]]
        up = new

def read(path):
    """finished model as surfaces: material, points, uv (v down), clockwise triangles; without its collision shape"""
    pts, faces = lwo.read(open(path, 'rb').read()); S = {}
    for f, mat, uv in faces:
        if 'collision' in mat: continue
        s = S.setdefault(mat, ({}, [], [], [])); ids = []
        for i, (u, v) in zip(f, uv):
            k = (i, round(u, 6), round(v, 6))
            if k not in s[0]: s[0][k] = len(s[1]); s[1].append(pts[i]); s[2].append((u, 1-v))
            ids.append(s[0][k])
        s[3].extend((ids[0], ids[i], ids[i+1]) for i in range(1, len(ids)-1))
    return [(m, np.array(P, 'f8'), np.array(U), np.array(T)) for m, (_, P, U, T) in S.items()]

def samples(m):
    """points all over the game's own surfaces, with the joint that moves each one"""
    X, J = [], []
    for s in m.surfs:
        if any(k in s['shader'].lower() for k in ('flash', 'flare', 'beam', 'bulb')) and 'flashlight' not in s['shader'].lower().split('/')[-1]: continue
        P, j = m.skin(s), m.dense_weights(s).argmax(1)
        for t in s['tri']:
            for a in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (.34, .33, .33), (.6, .2, .2), (.2, .6, .2), (.2, .2, .6), (.5, .5, 0), (0, .5, .5), (.5, 0, .5)): X.append(np.dot(a, P[t])); J.append(j[t[int(np.argmax(a))]])
    return cKDTree(np.array(X)), np.array(J)

def cable(m, r, n):
    """a new steel cable down the joints below the first one: twisted strands, bending from joint to joint"""
    pitch = r*2.6; z = m.pos[1:n+1, 2]; at = np.arange(z[0], z[-1]-1e-6, -pitch/4); at = np.append(at, z[-1]); a = np.linspace(0, 2*np.pi, 13); P, U, W = [], [], []
    for h in at:
        i = max(0, min(n-2, int(np.searchsorted(-z, -h, 'right'))-1)); f = np.clip((z[i]-h)/(z[i]-z[i+1]), 0, 1)
        for b in a: q = r*(1+.16*np.cos(3*(b-h*2*np.pi/(pitch*6)))); P.append((m.pos[1, 0]+q*np.cos(b), m.pos[1, 1]+q*np.sin(b), h)); U.append((b/2/np.pi, -h/8)); w = np.zeros(len(m.names)); w[i+1], w[i+2] = 1-f, f; W.append(w)
    k = len(a); T = [t for i in range(len(at)-1) for j in range(k-1) for t in ((i*k+j, i*k+j+1, i*k+k+j), (i*k+j+1, i*k+k+j+1, i*k+k+j))]
    return ('textures/caves/metalswatch1', np.array(P), np.array(U), np.array(T), np.array(W))

def turned(prof, c, axis, n):
    """tube from (radius, distance) pairs along x or z"""
    a = np.linspace(0, 2*np.pi, n+1); k = n+1; P, U = [], []; run = np.append(0, np.cumsum(np.hypot(*np.diff(np.array(prof), axis=0).T)))
    for (r, h), v in zip(prof, run):
        for b in a: x, y = r*np.cos(b), r*np.sin(b); P.append(np.add(c, (h, x, y) if axis == 'x' else (x, y, h))); U.append((b*max(p[0] for p in prof)/32, v/32))
    T = [t for i in range(len(prof)-1) for j in range(n) for t in ((i*k+j, i*k+j+1, i*k+k+j), (i*k+j+1, i*k+k+j+1, i*k+k+j))]; return np.array(P), np.array(U), np.array(T)
def railing(m):
    """two rails and six posts that a falling body bends: every point moves like the game's rail beside it"""
    y = 1163.; rail = lambda z: [(.3, -188.6), (.8, -188.5), (1, -188.2)]+[(1, x) for x in np.arange(-187, 123.5, 3)]+[(1, 124.2), (.8, 124.5), (.3, 124.6)]; parts = [turned(rail(z), (0, y, z), 'x', 20) for z in (155., 175.)]
    for x in (-188., -120., -56., 8., 72., 124.):
        parts.append(turned([(3, 136), (3, 136.6), (2.7, 136.9), (1.7, 137), (1.6, 138.2), (1.35, 138.5), (1.1, 138.6)]+[(1.1, z) for z in np.arange(141, 174, 3)]+[(1.1, 175)], (x, y, 0), 'z', 20))
        for z in (155., 175.): parts.append(turned([(1, -2.4), (1.45, -2.3), (1.5, -2.1), (1.5, 2.1), (1.45, 2.3), (1, 2.4)], (x, y, z), 'x', 20))
    Q = np.vstack([m.skin(s) for s in m.surfs]); V = np.vstack([m.dense_weights(s) for s in m.surfs]); P, U, F, n = [], [], [], 0
    for p, u, t in parts: P.append(p); U.append(u); F.append(t[:, ::-1]+n); n += len(p)
    P = np.vstack(P); d, i = cKDTree(Q).query(P, 24); w = 1/(d+.5)**2; W = (V[i]*w[..., None]).sum(1)/w.sum(1)[:, None]; top = np.argsort(-W, 1)[:, 4:]; np.put_along_axis(W, top, 0, 1); W /= W.sum(1)[:, None]
    return ('textures/base_trim/stesilverswatch', P, np.vstack(U), np.vstack(F), W)

def fine(P, U, T, limit):
    """cuts long triangle edges in half until none is longer than limit, for parts that bend or break"""
    P, U, T = [*map(tuple, P)], [*map(tuple, U)], np.asarray(T)
    while True:
        X = np.array(P); e = np.stack([T, np.roll(T, -1, 1)], 2); size = np.linalg.norm(X[e[..., 0]]-X[e[..., 1]], axis=2); long = size.argmax(1); cut = size.max(1) > limit
        if not cut.any(): return X, np.array(U), T
        # an edge is halved on both sides at once, so no gaps open: each triangle has only its own longest edges cut that are the longest of a neighbour too, or are too long
        mid, new = {}, []
        for i, t in enumerate(T):
            m = []
            for a, b, s in zip(t, np.roll(t, -1), size[i]):
                if s <= limit: m.append(None); continue
                k = (min(a, b), max(a, b))
                if k not in mid: mid[k] = len(P); P.append(tuple((X[a]+X[b])/2)); U.append(tuple((np.array(U[a])+np.array(U[b]))/2))
                m.append(mid[k])
            (a, b, c), (ab, bc, ca) = t, m; n = sum(x is not None for x in m)
            if n == 0: new.append((a, b, c))
            elif n == 3: new += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
            else:
                while ab is None or (n == 2 and ca is not None): a, b, c, ab, bc, ca = b, c, a, bc, ca, ab
                new += [(a, ab, c), (ab, b, c)] if n == 1 else [(a, ab, c), (ab, bc, c), (ab, b, bc)]
        T = np.array(new)

def soft(m, P, step=2.0):
    """weights for parts that bend: those of the nearest places on the game's own surfaces"""
    X, W = [], []
    for s in m.surfs:
        if 'gui' in s['shader'].lower() or 'glow' in s['shader'].lower() or 'light' in s['shader'].lower(): continue
        Q, D = m.skin(s), m.dense_weights(s)
        for t in s['tri']:
            n = int(np.ceil(max(np.linalg.norm(Q[t[i]]-Q[t[i-1]]) for i in range(3))/step)); i, j = np.mgrid[:n+1, :n+1]; k = i+j <= n; b = np.stack([i[k], j[k], n-i[k]-j[k]], 1)/n; X.append(b@Q[t]); W.append(b@D[t])
    d, i = cKDTree(np.vstack(X)).query(P, 24); w = 1/(d+1)**2; W = (np.vstack(W)[i]*w[..., None]).sum(1)/w.sum(1)[:, None]; top = np.argsort(-W, 1)[:, 4:]; np.put_along_axis(W, top, 0, 1); return W/W.sum(1)[:, None]

def torn(P, U, T, tree, joint, mid):
    """a door that breaks: every triangle goes to the nearest piece of the game's door, small parts stay whole, and the torn edges get walls down to the middle of the leaf"""
    part = lone(P, T); j = np.zeros(len(T), int)
    for c in np.unique(part):
        k = np.where(part == c)[0]; Q = P[np.unique(T[k])]; near = joint[tree.query(P[T[k]].mean(1))[1]]; j[k] = np.bincount(near).argmax() if np.ptp(Q, 0).max() < 14 else near
    for _ in range(3):   # single triangles join the piece around them, which makes the tear less ragged
        key = np.unique(np.round(P, 3), axis=0, return_inverse=True)[1].ravel()[T]; E = {}
        for i, t in enumerate(key):
            for a, b in zip(t, np.roll(t, -1)): E.setdefault((min(a, b), max(a, b)), []).append(i)
        vote = [[j[o] for a, b in zip(t, np.roll(t, -1)) for o in E[min(a, b), max(a, b)] if o != i] for i, t in enumerate(key)]; j = np.array([max(set(v), key=v.count) if v and max(v.count(x) for x in v) >= 2 and v.count(j[i]) == 0 else j[i] for i, v in enumerate(vote)])
    X, V, F, J = [], [], [], []
    for i, t in enumerate(T):
        n = len(X); X += [*P[t]]; V += [*U[t]]; J += [j[i]]*3; F.append((n, n+1, n+2))
        for e in range(3):
            a, b = key[i][e], key[i][(e+1) % 3]
            if any(j[o] != j[i] for o in E[min(a, b), max(a, b)]):
                p, q = P[t[e]], P[t[(e+1) % 3]]; n = len(X); X += [p, q, q*(1, 0, 1)+(0, mid, 0), p*(1, 0, 1)+(0, mid, 0)]; V += [U[t[e]]+.003, U[t[(e+1) % 3]]+.003]*2; J += [j[i]]*4; F += [(n+1, n, n+3), (n+1, n+3, n+2)]
    # the door's own corners are shared again within a piece, so it stays smooth; the walls keep hard edges
    X, V, F, J = np.array(X), np.array(V), np.array(F), np.array(J); wall = np.ones(len(X), bool)
    up = (F[:, 0]+1 == F[:, 1]) & (F[:, 1]+1 == F[:, 2]); wall[F[up].ravel()] = False
    k = np.column_stack([np.round(X, 4), np.round(V, 5), J, np.where(wall, np.arange(len(X)), -1)]); first, inv = np.unique(k, axis=0, return_index=True, return_inverse=True)[1:]
    return X[first], V[first], inv.ravel()[F], J[first]

def flat(P, T):
    """does unsmoothedTangents come closer to the baked normals? The engine works out the normals of anything on a skeleton itself and counts every
    triangle around a point alike, while the detail was baked with the big faces leading, so big flat plates would shade towards their bevels"""
    c = np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]); a = np.linalg.norm(c, axis=1); n = c/np.maximum(a, 1e-9)[:, None]
    k = np.unique(np.round(P, 3), axis=0, return_inverse=True)[1].ravel(); alike, baked, lead, most = np.zeros((k.max()+1, 3)), np.zeros((k.max()+1, 3)), np.zeros_like(P), np.zeros(len(P))
    for i in range(3): np.add.at(alike, k[T[:, i]], n); np.add.at(baked, k[T[:, i]], n*a[:, None]**2)
    for t in np.argsort(a): lead[T[t]] = n[t]
    unit = lambda v: v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9); want = unit(unit(baked)[k][T].mean(1))
    off = [np.degrees(np.arccos(np.clip((unit(v[T].mean(1))*want).sum(1), -1, 1))) for v in (unit(alike)[k], lead)]; o = [np.argsort(x) for x in off]
    (m0, q0), (m1, q1) = [((x*a).sum()/a.sum(), x[i][min(np.searchsorted(np.cumsum(a[i])/a.sum(), .95), len(x)-1)]) for x, i in zip(off, o)]
    return m1+q1/3 < m0+q0/3

def flat_materials(out, roots, names):
    """a copy of each material with unsmoothedTangents, called name_rig: the same prop standing still keeps its own normals"""
    file = os.path.join(out, 'materials/01_d3r_moving.mtr'); os.makedirs(os.path.dirname(file), exist_ok=True); have = open(file).read() if os.path.exists(file) else '// written by tools/models/props/moving.py, CC BY-NC-SA 4.0\n'
    text = '\n'.join(open(f, errors='replace').read() for r in reversed(roots) for f in sorted(glob.glob(os.path.join(r, 'materials/*.mtr'))))
    for n in names:
        if re.search(r'(?m)^%s_rig$' % re.escape(n), have): continue
        body = re.search(r'(?m)^%s\s*\n(\{.*?\n\})' % re.escape(n), text, re.S); assert body, 'no material '+n
        have += '\n%s_rig\n%s\n' % (n, body[1].replace('{', '{\n\tunsmoothedTangents', 1))
    open(file, 'w', newline='\n').write(have)

def build(name, out, roots):
    if name in SAME: src = next(p for p in (os.path.join(r, 'models/'+SAME[name]+'.md5mesh') for r in reversed(roots)) if os.path.exists(p)); os.makedirs(os.path.join(out, 'models', os.path.dirname(name)), exist_ok=True); shutil.copyfile(src, os.path.join(out, 'models/'+name+'.md5mesh')); print('INFO', name, 'copy'); return
    rows, stay = MODELS[name]; file = 'models/'+name+'.md5mesh'; m = game.mesh(file); tree, joint = samples(m); surfs = []; used = {}
    for path, R, t, k, test in rows:
        root = next((r for r in reversed(roots) if os.path.exists(os.path.join(r, path))), None); assert root, 'not finished yet: '+path
        t = np.array([m.pos[-1][i] if v is None else v for i, v in enumerate(t)], 'f8')
        for mat, P, U, T in read(os.path.join(root, path)):
            if test: T = T[test(P[T].mean(1))]
            P = P@np.array(R).T*k+t
            if name in SOFT: P, U, T = fine(P, U, T, SOFT[name]); surfs.append((mat, P, U, T, soft(m, P))); continue
            if name in TORN and 'd3r_' in mat: mid, own = TORN[name][mat.split('/')[-1]]; o = np.isin(joint, [m.names.index(x) for x in own]); P, U, T = fine(P, U, T, 8); P, U, T, j = torn(P, U, T, cKDTree(tree.data[o]), joint[o], mid); surfs.append((mat, P, U, T, np.eye(len(m.names))[j])); print('INFO', len(T), 'triangles in', len(np.unique(j)), 'pieces'); continue
            part = lone(P, T); W = np.zeros((len(P), len(m.names)))
            for c in np.unique(part):
                v = np.unique(T[part == c]); z = P[v, 2]
                if name in SLINGS and np.ptp(z) > 100: a, b = (m.names.index(x) for x in SLINGS[name]); f = (z.max()-z)/np.ptp(z); W[v, a], W[v, b] = 1-f, f; continue
                _, near = tree.query(P[v]); j = np.bincount(joint[near]).argmax(); W[v, j] = 1; used[m.names[j]] = used.get(m.names[j], 0)+int((part == c).sum())
            keep = np.unique(T); new = np.full(len(P), -1); new[keep] = np.arange(len(keep)); surfs.append((mat, P[keep], U[keep], new[T], W[keep]))
    if name.endswith('/railing'): surfs.append(railing(m))
    surfs += [cable(m, *c) for k, c in CABLES.items() if k == name]
    surfs += [(s['shader'], m.skin(s), s['vert'][:, :2], s['tri'], m.dense_weights(s)) for s in m.surfs if any(k in s['shader'].lower().split('/')[-1] for k in stay)]
    rig = {x[0] for x in surfs if 'd3r_' in x[0] and (name in TORN or flat(x[1], np.asarray(x[3])))}; flat_materials(out, roots, sorted(rig)); surfs = [(x[0]+'_rig' if x[0] in rig else x[0], *x[1:]) for x in surfs]
    os.makedirs(os.path.dirname(os.path.join(out, file)), exist_ok=True); m.write(os.path.join(out, file), surfs, 'tools/models/props/moving.py')
    print('INFO', name, sum(len(s[3]) for s in surfs), 'triangles', used, 'flat:', sorted(x.split('/')[-1] for x in rig), flush=True)

if __name__ == '__main__':
    a = sys.argv[1:]; only = a[a.index('--only')+1:] if '--only' in a else [*MODELS, *SAME]; a = a[:a.index('--only')] if '--only' in a else a
    for n in only: build(next(k for k in (*MODELS, *SAME) if k == n or k.endswith('/'+n)), a[0], a[1:])
