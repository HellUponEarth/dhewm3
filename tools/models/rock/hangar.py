#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rebuilds the rock walls of Mars City's hangar as real geometry.

The hangar's rock is one model of the game (models/mapobjects/hangar/hangar1b.lwo): 489 triangles for a canyon 3,000 units
high. This reads that model from the player's own copy of the game, cuts it finely where people can get near it, breaks
the surface up into ledges and blocks, and writes a model of the same name for the mod folder. The result is made from
the game's model, so it is only for the player's own computer: never commit or ship it.

  hangar.py --base "DOOM 3/base" --out D3R_folder

Collision stays exactly as it was: the original triangles go along as invisible collision surfaces."""
import argparse, glob, os, sys, zipfile
import numpy as np
from scipy.spatial import cKDTree
from scipy.sparse import coo_matrix, diags
from scipy.sparse.linalg import factorized
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..')]
import lwo, lwoin

MODEL = 'models/mapobjects/hangar/hangar1b.lwo'; ROCK = 'textures/rock/lanrock1'; NAME = 'd3r_models/city/hangarrock'
PILLAR, PILLARWALL = 'models/mapobjects/hangar/pillar1.lwo', 'textures/enpro/enwall13b'
ORIGIN = np.array([798, -1711, -192.])          # where mars_city1 puts the model
UNITS = 240.                                    # units one repeat of the rock picture covers
NEAR, FAR = 5.5, 50.                            # edge length beside the walkways and far away
SECTORS = 12

def unit(v): return v/(np.linalg.norm(v, axis=-1, keepdims=True)+1e-12)

class Paks:
    """the game's files, later paks win"""
    def __init__(s, base): s.z = [zipfile.ZipFile(f) for f in sorted(glob.glob(os.path.join(base, '*.pk4')), reverse=True)]; s.n = [{n.lower(): n for n in z.namelist()} for z in s.z]
    def __call__(s, path):
        for z, n in zip(s.z, s.n):
            if path in n: return z.read(n[path])
        raise FileNotFoundError(path)

def weld(V, eps=.02):
    q = np.round(V.reshape(-1, 3)/eps).astype(np.int64); _, first, inv = np.unique(q, axis=0, return_index=True, return_inverse=True); return V.reshape(-1, 3)[first], inv.reshape(-1, 3)

def walkable(paks, name='mars_city1', floors=False):
    """points where somebody could stand, from the navigation file: the edges of its areas, and with floors also their insides"""
    t = paks('maps/game/%s.aas48' % name).decode('latin1'); sec = lambda k: t[t.index('{', t.index('\n'+k+' '))+1:]
    def rows(k):
        s = sec(k); n = int(t[t.index('\n'+k+' ')+len(k)+2:].split()[0]); out = []
        for l in s.split('\n'):
            if '(' in l: out.append([float(x) for x in l.replace('(', ' ').replace(')', ' ').split()[1:]])
            if len(out) == n: break
        return np.array(out)
    v, e = rows('vertices'), rows('edges').astype(int); a, b = v[e[:, 0]], v[e[:, 1]]; n = np.ceil(np.linalg.norm(a-b, axis=1)/40).astype(int)+1; out = [a+(b-a)*(np.arange(k)/k)[:, None] for a, b, k in zip(a, b, n)]
    if floors:
        f, i = rows('faces').astype(int), rows('edgeIndex').astype(int)[:, 0]; r = np.random.default_rng(2)
        for _, flags, _, _, first, num in f:
            if not flags & 4: continue                                   # only what one can stand on
            k = i[first:first+num]; q = np.where(k < 0, e[np.abs(k), 1], e[np.abs(k), 0]); q = v[q]; t = np.stack([np.broadcast_to(q[0], (num-2, 3)), q[1:-1], q[2:]], 1); area = np.linalg.norm(np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0]), axis=1)/2
            j = np.repeat(np.arange(num-2), np.ceil(area/900).astype(int)); out.append(np.einsum('nk,nkj->nj', r.dirichlet([1, 1, 1], len(j)), t[j]))
    return np.concatenate(out)

def level(paks, name='mars_city1', low=(120, -2560, -2200), high=(1640, -880, 1000)):
    """dense points on the level's own walls"""
    import re
    t = paks('maps/game/%s.proc' % name).decode('latin1'); P = []
    for m in t.split('model { /* name = */ ')[1:]:
        if not m.startswith('"_area'): continue
        for s in re.finditer(r'/\* numVerts = \*/ (\d+) /\* numIndexes = \*/ (\d+)([^{}]*)', m.split('interAreaPortals')[0]):
            nv = int(s[1]); x = np.array(s[3].replace('(', ' ').replace(')', ' ').split(), 'f8'); P.append(x[:nv*8].reshape(nv, 8)[:, :3][x[nv*8:].astype(int).reshape(-1, 3)])
    P = np.concatenate(P); lo, hi = P.min(1), P.max(1); P = P[np.all((hi > low) & (lo < high), 1)]; out = [P.reshape(-1, 3)]
    a = np.linalg.norm(np.cross(P[:, 1]-P[:, 0], P[:, 2]-P[:, 0]), axis=1)/2; n = np.ceil(a/60).astype(int); r = np.random.default_rng(1); k = np.repeat(np.arange(len(P)), n); u = r.random((len(k), 2)); u[u.sum(1) > 1] = 1-u[u.sum(1) > 1]
    out.append(P[k, 0]+(P[k, 1]-P[k, 0])*u[:, :1]+(P[k, 2]-P[k, 0])*u[:, 1:]); return np.concatenate(out)

def flatten(P, F, UV, rounds=60, base=None):
    """lays the coarse rock out flat with as little stretching as it allows (as rigid as possible), in units"""
    key = np.concatenate([F.reshape(-1, 1).astype('f8'), np.round(UV.reshape(-1, 2)*(1000 if base is None else 1), 1)], 1); _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); G = inv.reshape(-1, 3); p3 = P[F]; n = len(first)
    e1, e2 = p3[:, 1]-p3[:, 0], p3[:, 2]-p3[:, 0]; x = unit(e1); nn = unit(np.cross(e1, e2)); y = np.cross(nn, x); L = np.stack([np.zeros((len(F), 2)), np.stack([(e1*x).sum(1), (e1*y).sum(1)], 1), np.stack([(e2*x).sum(1), (e2*y).sum(1)], 1)], 1)
    U = UV.reshape(-1, 2)[first]; sign = np.sign(np.median(np.linalg.det(np.stack([U[G[:, 1]]-U[G[:, 0]], U[G[:, 2]]-U[G[:, 0]]], 1)))); U = U*[sign, 1]
    U = U*np.sqrt(np.linalg.norm(np.cross(e1, e2), axis=1).sum()/np.abs(np.linalg.det(np.stack([U[G[:, 1]]-U[G[:, 0]], U[G[:, 2]]-U[G[:, 0]]], 1))).sum())
    W = []; I = []; J = []
    for a, b, c in ((0, 1, 2), (1, 2, 0), (2, 0, 1)):
        u, v = L[:, a]-L[:, c], L[:, b]-L[:, c]; w = np.clip((u*v).sum(1)/np.abs(u[:, 0]*v[:, 1]-u[:, 1]*v[:, 0]), .05, 20); W.append(w); I.append(G[:, a]); J.append(G[:, b])
    A = coo_matrix((np.concatenate(W), (np.concatenate(I), np.concatenate(J))), (n, n)); A = (A+A.T).tocsr(); solve = factorized((diags(np.asarray(A.sum(1)).ravel()+1e-6)-A).tocsc())
    for _ in range(rounds):
        S = np.zeros((len(F), 2, 2))
        for w, a, b in zip(W, (0, 1, 2), (1, 2, 0)): S += w[:, None, None]*np.einsum('ni,nj->nij', U[G[:, a]]-U[G[:, b]], L[:, a]-L[:, b])
        q, _, h = np.linalg.svd(S); d = np.sign(np.linalg.det(q @ h)); q[:, :, 1] *= d[:, None]; R = q @ h; rhs = np.zeros((n, 2))
        for w, a, b in zip(W, (0, 1, 2), (1, 2, 0)): e = w[:, None]*np.einsum('nij,nj->ni', R, L[:, a]-L[:, b]); np.add.at(rhs, G[:, a], e); np.add.at(rhs, G[:, b], -e)
        U = np.stack([solve(rhs[:, 0]), solve(rhs[:, 1])], 1)
    J = np.stack([U[G[:, 1]]-U[G[:, 0]], U[G[:, 2]]-U[G[:, 0]]], 2) @ np.linalg.inv(np.stack([L[:, 1], L[:, 2]], 2)+np.eye(2)*1e-9); sv = np.linalg.svd(J, compute_uv=False); print('stretch', np.percentile(sv[:, 0]/np.maximum(sv[:, 1], 1e-6), [50, 90, 99]).round(2), 'folded', (np.linalg.det(J) < 0).sum())
    return U[G]

def refine(P, F, C, size, most=14):
    """cuts triangles until no edge is longer than size(midpoint). P points, F triangles, C values at the corners"""
    for _ in range(most):
        e = np.sort(np.stack([F, np.roll(F, -1, 1)], 2), 2).reshape(-1, 2); k = e[:, 0]*len(P)+e[:, 1]; u, first, inv = np.unique(k, return_index=True, return_inverse=True); a, b = e[first].T
        mid = (P[a]+P[b])/2; cut = np.linalg.norm(P[a]-P[b], axis=1) > size(mid); 
        if not cut.any(): break
        new = np.where(cut, len(P)+np.cumsum(cut)-1, -1); P = np.concatenate([P, mid[cut]]); M = new[inv].reshape(-1, 3); c = (M >= 0).sum(1); oF, oC = [F[c == 0]], [C[c == 0]]; D = (C+np.roll(C, -1, 1))/2
        def add(f, cc): oF.append(f); oC.append(cc)
        s = np.flatnonzero(c == 3)
        if len(s):
            f, m, g, d = F[s], M[s], C[s], D[s]
            for i in range(3): add(np.stack([f[:, i], m[:, i], m[:, i-1]], 1), np.stack([g[:, i], d[:, i], d[:, i-1]], 1))
            add(m, d)
        for r in range(3):
            s = np.flatnonzero((c == 1) & (M[:, r] >= 0)); i, j, k = r, (r+1) % 3, (r+2) % 3
            if len(s): add(np.stack([F[s, i], M[s, i], F[s, k]], 1), np.stack([C[s, i], D[s, i], C[s, k]], 1)); add(np.stack([M[s, i], F[s, j], F[s, k]], 1), np.stack([D[s, i], C[s, j], C[s, k]], 1))
            s = np.flatnonzero((c == 2) & (M[:, r] < 0))      # edge r stays whole
            if len(s):
                add(np.stack([M[s, j], F[s, k], M[s, k]], 1), np.stack([D[s, j], C[s, k], D[s, k]], 1)); one = np.linalg.norm(P[F[s, i]]-P[M[s, j]], axis=1) < np.linalg.norm(P[F[s, j]]-P[M[s, k]], axis=1)
                for t, q in ((s[one], ((0, i), (0, j), (1, j), (0, i), (1, j), (1, k))), (s[~one], ((0, i), (0, j), (1, k), (0, j), (1, j), (1, k)))):
                    f = np.stack([(M if w else F)[t, x] for w, x in q], 1); g = np.stack([(D if w else C)[t, x] for w, x in q], 1); add(f.reshape(-1, 3), g.reshape(-1, 3, C.shape[2]))
        F, C = np.concatenate(oF), np.concatenate(oC)
    return P, F, C

def noise(p, seed):
    """smooth 3D noise, -1..1"""
    i = np.floor(p).astype(np.int64); f = p-i; w = f*f*f*(f*(f*6-15)+10); r = 0.
    for c in np.ndindex(2, 2, 2):
        h = i+c; k = (h[:, 0]*73856093 ^ h[:, 1]*19349663 ^ h[:, 2]*83492791 ^ seed*2654435761) & 0xffffffff; k = ((k ^ k >> 15)*2246822519) & 0xffffffff; k = ((k ^ k >> 13)*3266489917) & 0xffffffff; k ^= k >> 16
        g = np.stack([(k & 1023)/511.5-1, (k >> 10 & 1023)/511.5-1, (k >> 20 & 1023)/511.5-1], 1); r = r+((f-c)*g).sum(1)*np.prod(np.where(c, w, 1-w), 1)
    return r*1.4

def fbm(p, seed, n): return sum(noise(p*2**k, seed+k)*.5**k for k in range(n))

def blocks(p, size, seed, squash=(1, 1, 1)):
    """broken rock: every cell is its own flat, tilted face. Returns height -1..1 and the distance to the nearest crack"""
    r = np.random.default_rng(seed); q = p/size*squash; lo = np.floor(q.min(0))-2; n = (np.ceil(q.max(0))+2-lo).astype(int); g = np.stack(np.meshgrid(*map(np.arange, n), indexing='ij'), -1).reshape(-1, 3); c = lo+g+r.random((len(g), 3))
    d, i = cKDTree(c).query(q, 2, workers=-1); t = r.normal(size=c.shape)*.8; h = r.uniform(-.6, .6, len(c)); i = i[:, 0]; return np.clip(h[i]+((q-c[i])*t[i]).sum(1), -1.2, 1.2), (d[:, 1]-d[:, 0])

def carve(p):
    """how deep the rock is cut at a point, 0..1 or so"""
    w = p+np.stack([fbm(p/150, 11+k, 3) for k in range(3)], 1)*38; tilt = w @ np.array([[1, 0, .22], [0, 1, -.16], [-.22, .16, 1]]).T    # beds lie a little askew
    a, ca = blocks(tilt, 150, 1, (1, 1, 1.7)); b, cb = blocks(tilt, 62, 2, (1, 1, 2.1)); c, cc = blocks(tilt, 25, 3, (1, 1, 1.8)); f = fbm(p/34, 31, 4); bed = noise(tilt*[1/260, 1/260, 1/26], 41)
    crack = np.exp(-(cb/.07)**2)*.22+np.exp(-(ca/.045)**2)*.3; return np.clip(.50+.40*a+.24*b+.10*c+.09*f+.08*bed+crack, 0, 1.25)

def rock(V, UV, reach, walls, depth):
    P, F = weld(V); base = flatten(P, F, UV); tree, wall = cKDTree(reach), cKDTree(walls)
    size = lambda m: np.clip(NEAR+(tree.query(m, workers=-1)[0]-60)*.034, NEAR, FAR)
    P, F, C = refine(P, F, base, size); n0 = len(P)
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); u, cnt = np.unique(e, axis=0, return_counts=True); rim = np.zeros(n0, bool); rim[u[cnt == 1]] = True
    A = coo_matrix((np.ones(len(u)*2), (np.r_[u[:, 0], u[:, 1]], np.r_[u[:, 1], u[:, 0]])), (n0, n0)).tocsr(); deg = np.asarray(A.sum(1)).ravel()[:, None]
    def normals(P): fn = np.cross(P[F[:, 1]]-P[F[:, 0]], P[F[:, 2]]-P[F[:, 0]]); N = np.zeros_like(P); [np.add.at(N, F[:, k], fn) for k in range(3)]; return unit(N)
    N = normals(P)                                                       # which way is out: smoothed far past the coarse creases
    for _ in range(60): N = unit(N+A @ N/deg)
    d = wall.query(P, workers=-1)[0]; edge = cKDTree(P[rim]).query(P, workers=-1)[0]; hold = np.clip(np.minimum(d/34, edge/60), 0, 1); hold = hold*hold*(3-2*hold)
    away = np.clip((tree.query(P, workers=-1)[0]-150)/500, 0, 1); deep = depth*(1+1.6*away); out = 2.
    X = P-N*np.minimum((carve(P)*deep-out)*hold, .7*d)[:, None]           # never far enough to come out in a room behind the wall
    for _ in range(2): X[~rim] += .12*((A @ X)/deg-X)[~rim]              # takes the finest zigzag off
    C = flatten(X, F, C, 12, base=P)                                     # spreads the picture evenly over the steep sides too
    return X, F, C, normals(X), hold

def check(X, F, V, reach):
    """no holes: the only open edges are the ones the game's own rock has; and nothing stands in anybody's way"""
    def rim(P, F): e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); u, c = np.unique(e, axis=0, return_counts=True); u = u[c == 1]; return np.linalg.norm(P[u[:, 0]]-P[u[:, 1]], axis=1).sum()
    a, b = rim(*weld(V)), rim(X, F); print('open edges: %.0f units before, %.0f now' % (a, b)); assert abs(a-b) < 1
    P, G = weld(V); r = np.random.default_rng(0); w = r.dirichlet([1, 1, 1], (len(G), 400)); s = np.einsum('nkc,ncj->nkj', w, P[G]).reshape(-1, 3)
    up = np.array([0, 0, 40]); print('nearest rock to a standing player: %.1f units before, %.1f now' % (cKDTree(s).query(reach+up)[0].min(), cKDTree(X).query(reach+up)[0].min()))

def sectors(c, k):
    """splits the wall into patches the engine can cull and thin out one by one"""
    r = np.random.default_rng(3); m = c[r.choice(len(c), k, False)]; s = c[r.choice(len(c), min(len(c), 20000), False)]
    for _ in range(25): i = cKDTree(m).query(s)[1]; m = np.stack([s[i == j].mean(0) if (i == j).any() else m[j] for j in range(k)])
    return cKDTree(m).query(c)[1]

def pillar(src, panel):
    """the hangar pillar that is a model of its own (pillar1.lwo): its four flat pictures become the wall panel of tools/models/panels"""
    S = []; pv, pt, pn, _ = panel; wide, tall = pv[..., 1].max(), pv[..., 2].max(); keep = {m: s for m, s in src.items() if m != PILLARWALL}; V, _, N, _ = src[PILLARWALL]; at = np.round(unit(np.cross(V[:, 1]-V[:, 0], V[:, 2]-V[:, 0]))); flat = np.abs(at[:, 2]) > .5; keep[PILLARWALL] = tuple(x[flat] for x in src[PILLARWALL][:3])+(src[PILLARWALL][3],); V, at = V[~flat], at[~flat]
    out = [[], [], []]
    for n in np.unique(at, axis=0):
        q = V[(at == n).all(1)].reshape(-1, 3); r = np.cross([0, 0, 1], n); w = q @ r; z = q[:, 2]; k = np.array([1, (w.max()-w.min())/wide, (z.max()-z.min())/tall]); M = np.stack([n, r, [0, 0, 1]])
        assert np.isclose(np.abs(n).sum(), 1), 'the pillar has a slanted side'; out[0].append((pv*k) @ M+n*(q @ n).max()+r*w.min()+np.array([0, 0, z.min()])); out[1].append(unit((pn/k) @ M)); out[2].append(pt)
    S.append(('d3r_models/city/enwall13', *(np.concatenate(o).reshape(-1, o[0].shape[-1]) for o in out), np.arange(len(out[0])*pv.size//3).reshape(-1, 3)))
    for m, (v, uv, n, col) in keep.items(): S.append((m, v.reshape(-1, 3), n.reshape(-1, 3), uv.reshape(-1, 2), np.arange(v.size//3).reshape(-1, 3))); lwo.COLOURS[m] = col
    v = np.concatenate([v for v, _, _, _ in src.values()]); S.append(('d3r_models/city/hangarmetal_clip', v.reshape(-1, 3), np.tile([0., 0, 1], (v.size//3, 1)), np.zeros((v.size//3, 2)), np.arange(v.size//3).reshape(-1, 3))); return S

def main():
    a = argparse.ArgumentParser(); a.add_argument('--base', required=True); a.add_argument('--out', required=True); a.add_argument('--pillar-only', action='store_true'); a.add_argument('--panel', help='enwall13.lwo of tools/models/panels: also rebuilds the pillar that is a model'); a.add_argument('--depth', type=float, default=30); o = a.parse_args(); paks = Paks(o.base)
    if o.panel: src = lwoin.read(paks(PILLAR)); lwo.COLOURS.clear(); os.makedirs(os.path.dirname(os.path.join(o.out, PILLAR)), exist_ok=True); lwo.write(os.path.join(o.out, PILLAR), pillar(src, next(iter(lwoin.read(open(o.panel, 'rb').read()).values()))))
    if o.pillar_only: return
    src = lwoin.read(paks(MODEL)); V, UV, _, _ = src[ROCK]; reach = walkable(paks); walls = level(paks); print('reach', len(reach), 'level points', len(walls))
    X, F, C, N, hold = rock(V+ORIGIN, UV, reach, walls, o.depth); X = X-ORIGIN; print('rock: %d triangles from %d' % (len(F), len(V))); check(X+ORIGIN, F, V+ORIGIN, reach)
    S = []; lwo.COLOURS.clear()
    for m, (v, uv, n, col) in src.items():
        if m != ROCK: S.append((m, v.reshape(-1, 3), n.reshape(-1, 3), uv.reshape(-1, 2), np.arange(v.size//3).reshape(-1, 3))); lwo.COLOURS[m] = col
    g = sectors(X[F].mean(1), SECTORS)
    for k in range(SECTORS):
        f = F[g == k]; key = np.concatenate([f.reshape(-1, 1).astype('f8'), np.round(C[g == k].reshape(-1, 2), 1)], 1); _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); p = f.reshape(-1)[first]
        S.append(('%s_%02d' % (NAME, k), X[p], N[p], C[g == k].reshape(-1, 2)[first]/UNITS, inv.reshape(-1, 3)))
    solid = lambda m, tris: (m, tris.reshape(-1, 3), np.tile([0., 0, 1], (tris.size//3, 1)), np.zeros((tris.size//3, 2)), np.arange(tris.size//3).reshape(-1, 3))
    S.append(solid(NAME+'_clip', V)); S.append(solid('d3r_models/city/hangarmetal_clip', np.concatenate([v for m, (v, _, _, _) in src.items() if m != ROCK and '/sfx/' not in m and 'wire' not in m])))
    path = os.path.join(o.out, MODEL); os.makedirs(os.path.dirname(path), exist_ok=True); lwo.write(path, S); print(path, os.path.getsize(path)//1048576, 'MB')
    lines = ["// Hangar rock of Mars City, written by tools/models/rock/hangar.py", '']
    for k in range(SECTORS): lines.append('%s_%02d\n{\n\tstone\n\tnoSelfShadow\n\tnoshadows\n\tnoDisplacement\n\tbumpmap\t%s_n.tga\n\tdiffusemap\t%s_d.tga\n\tpbrMap\t%s_orm.tga\n}\n' % (NAME, k, NAME, NAME, NAME))
    for m, s in ((NAME+'_clip', 'stone'), ('d3r_models/city/hangarmetal_clip', 'metal')): lines.append('%s\n{\n\tcollision\n\t%s\n\tnoshadows\n}\n' % (m, s))
    os.makedirs(os.path.join(o.out, 'materials'), exist_ok=True); open(os.path.join(o.out, 'materials/00_d3r_hangarrock.mtr'), 'w', newline='\n').write('\n'.join(lines))
if __name__ == '__main__': main()
