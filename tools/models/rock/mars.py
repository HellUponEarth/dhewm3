#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rebuilds the canyon outside Mars City Underground as real geometry, like hangar.py does with the hangar's rock.

The canyon is three models of the game (mc_ug_out*.lwo) in three materials: rock, sand, and a strip where one fades into
the other. This reads them from the player's own copy of the game and makes two surfaces of them: broken rock, and sand
that lies in drifts against it. The fade becomes real, because rock really comes up through the sand. The result is made
from the game's models, so it is only for the player's own computer: never commit or ship it.

  mars.py --base "DOOM 3/base" --out D3R_folder

Collision stays exactly as it was: the original triangles go along as invisible collision surfaces."""
import argparse, os
import numpy as np
from hangar import Paks, walkable, level, flatten, refine, weld, unit, fbm, noise, carve, sectors, cKDTree, coo_matrix, lwo, lwoin
MAP = 'mc_underground'; MODELS = ['models/mapobjects/mc_underground/outside/mc_ug_out%s.lwo' % k for k in ('', '2', '3')]; ORIGIN = np.array([-864, -2056, -192.])
ROCK, SAND, FADE = 'textures/rock/sharprock', 'textures/rock/skysandnew', 'textures/rock/skysandnew_sharprock'
NAME, SANDNAME = 'd3r_models/city/marsrock', 'd3r_models/city/marssand'; UNITS, SANDUNITS = 300., 160.
NEAR, FAR, PATCHES = 7., 46., (6, 9, 1)

def smooth(x): x = np.clip(x, 0, 1); return x*x*(3-2*x)

def main():
    a = argparse.ArgumentParser(); a.add_argument('--base', required=True); a.add_argument('--out', required=True); a.add_argument('--depth', type=float, default=34); o = a.parse_args(); paks = Paks(o.base)
    V, UV, S, M, other = [], [], [], [], []
    for k, m in enumerate(MODELS):
        reds = {}; src = lwoin.read(paks(m), reds); other.append({n: s for n, s in src.items() if n not in (ROCK, SAND, FADE)})
        for n, w in ((ROCK, 0.), (SAND, 1.), (FADE, None)):
            if n in src: v, uv = src[n][:2]; V.append(v+ORIGIN); UV.append(uv+[0, 0] if n != SAND else uv); S.append(np.full(v.shape[:2], w) if w is not None else reds[n]); M.append(np.full(len(v), k))
    V, UV, S, M = map(np.concatenate, (V, UV, S, M)); P, F = weld(V); num = np.bincount(F.ravel(), minlength=len(P)); s0 = np.bincount(F.ravel(), S.ravel(), len(P))/num
    ok = (F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2]); F, UV, M = F[ok], UV[ok], M[ok]
    reach = walkable(paks, MAP, True); lo, hi = P.min(0)-300, P.max(0)+300; reach = reach[np.all((reach > lo) & (reach < hi), 1)]; walls = level(paks, MAP, tuple(lo+300), tuple(hi-300)); print('triangles', len(F), 'reach', len(reach), 'level points', len(walls))
    tree, wall = cKDTree(reach), cKDTree(walls); size = lambda m: np.clip(NEAR+(tree.query(m, workers=-1)[0]-150)*.028, NEAR, FAR)
    mix = np.flatnonzero((S > .02).any(1) & (S < .98).any(1)); r = np.random.default_rng(4); seam = cKDTree((r.dirichlet([1, 1, 1], (len(mix), 400)) @ V[mix]).reshape(-1, 3)); fine = lambda m: np.maximum(size(m)*np.clip(.42+seam.query(m, workers=-1)[0]/120, .42, 1), 4.5)      # finer where sand meets rock
    base = flatten(P, F, UV); s = s0; C = np.concatenate([base, s0[F][..., None], np.repeat(M[:, None], 3, 1)[..., None]], 2); P0, F0 = P, F
    P, F, C = refine(P, F, C, fine); n = len(P); s = np.zeros(n); s[F.ravel()] = C[..., 2].ravel(); M = np.rint(C[:, 0, 3]).astype(int)
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); u, cnt = np.unique(e, axis=0, return_counts=True); rim = np.zeros(n, bool); rim[u[cnt == 1]] = True
    A = coo_matrix((np.ones(len(u)*2), (np.r_[u[:, 0], u[:, 1]], np.r_[u[:, 1], u[:, 0]])), (n, n)).tocsr(); deg = np.asarray(A.sum(1)).ravel()[:, None]
    def normals(P): f = np.cross(P[F[:, 1]]-P[F[:, 0]], P[F[:, 2]]-P[F[:, 0]]); N = np.zeros_like(P); [np.add.at(N, F[:, k], f) for k in range(3)]; return unit(N)
    N0 = N = normals(P)
    for _ in range(60): N = unit(N+A @ N/deg)
    d = wall.query(P, workers=-1)[0]; edge = cKDTree(P[rim]).query(P, workers=-1)[0]; hold = smooth(np.minimum(d/34, edge/60)); far = tree.query(P, workers=-1)[0]
    foot = smooth((far-26)/60)                                           # stays put right beside the walkways; nobody can stand on it
    away = np.clip((far-150)/700, 0, 1); broken = carve(P)*(1-.75*away)+carve(P/2.6)*(.35+.65*away)      # far off only broad blocks: the triangles there are too big for small ones
    cutin = np.clip(broken*o.depth*(.8+2.0*away)-2, -2, None)*(1-.6*s); flat = 1.2*(carve(P*1.7)-.5); t = P @ np.array([[1, .25, 0], [-.25, 1, 0], [0, 0, 1]]).T
    fade = np.clip(s+(noise(P/46, 61)*.35+noise(P/17, 62)*.2)*4*s*(1-s), 0, 1)
    rock = (cutin*foot+flat*(1-foot))+9*fade**2
    ripple = 1.1*np.sin(t[:, 0]/3.4+2.2*noise(P/40, 63)+1.2*noise(P/13, 64))*np.clip(N0[:, 2]*2-1, 0, 1)*np.clip((24-size(P))/8, 0, 1); drift = (4+10*away)*foot*(fbm(P/90, 65, 3)+.4); sand = fade*(drift-ripple*.45)+(1-fade)*(np.maximum(rock, 0)+7)
    X = P-N*np.minimum(rock*hold, .7*d)[:, None]; Y = P-N*np.minimum(sand*np.where(s > .999, hold, np.maximum(hold, .15)), .7*d)[:, None]
    for _ in range(2): X[~rim] += .12*((A @ X)/deg-X)[~rim]
    isrock, issand = (s[F] < .999).any(1), (s[F] > .001).any(1); print('rock %d, sand %d triangles' % (isrock.sum(), issand.sum()))
    fr = F[isrock]; used, inv = np.unique(fr, return_inverse=True); CR = flatten(X[used], inv.reshape(-1, 3), C[isrock][..., :2], 12, base=X[used])
    sanduv = Y[:, :2]+N[:, :2]*Y[:, 2:]*-1      # follows the slopes, so that their sides are not smeared
    NX, NY = normals(X), normals(Y); solid = lambda m, t: (m, t.reshape(-1, 3), np.tile([0., 0, 1], (t.size//3, 1)), np.zeros((t.size//3, 2)), np.arange(t.size//3).reshape(-1, 3)); lines = ['// The canyon outside Mars City, written by tools/models/rock/mars.py', '']; first = 0
    for k, path in enumerate(MODELS):
        out = []; lwo.COLOURS.clear()
        for m, (v, uv, nn, col) in other[k].items(): out.append((m, v.reshape(-1, 3), nn.reshape(-1, 3), uv.reshape(-1, 2), np.arange(v.size//3).reshape(-1, 3))); lwo.COLOURS[m] = col
        for name, f, c, W, NN, parts in ((NAME, fr[M[isrock] == k], CR[M[isrock] == k]/UNITS, X, NX, PATCHES[k]), (SANDNAME, F[issand & (M == k)], sanduv[F[issand & (M == k)]]/SANDUNITS, Y, NY, max(1, PATCHES[k]//3))):
            if not len(f): continue
            g = sectors(W[f].mean(1), parts) if parts > 1 else np.zeros(len(f), int)
            for j in range(parts):
                q = f[g == j]; w = c[g == j]
                if not len(q): continue
                key = np.concatenate([q.reshape(-1, 1).astype('f8'), np.round(w.reshape(-1, 2)*2000)], 1); _, at, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); p = q.reshape(-1)[at]
                mat = '%s_%d%02d' % (name, k, j); out.append((mat, W[p]-ORIGIN, NN[p], w.reshape(-1, 2)[at], inv.reshape(-1, 3)))
                lines.append('%s\n{\n\tstone\n\tnoSelfShadow\n\tnoshadows\n\tnoDisplacement\n\tbumpmap\t%s_n.tga\n\tdiffusemap\t%s_d.tga\n\tpbrMap\t%s_orm.tga\n}\n' % (mat, name, name, name))
        src = lwoin.read(paks(path)); out.append(solid(NAME+'_clip', np.concatenate([src[m][0] for m in (ROCK, SAND, FADE) if m in src])))
        if other[k]: out.append(solid(NAME+'metal_clip', np.concatenate([v[0] for v in other[k].values()])))
        f = os.path.join(o.out, path); os.makedirs(os.path.dirname(f), exist_ok=True); lwo.write(f, out); print(path, os.path.getsize(f)//1048576, 'MB', sum(len(x[4]) for x in out), 'triangles')
    for m, t in ((NAME+'_clip', 'stone'), (NAME+'metal_clip', 'metal')): lines.append('%s\n{\n\tcollision\n\t%s\n\tnoshadows\n}\n' % (m, t))
    os.makedirs(os.path.join(o.out, 'materials'), exist_ok=True); open(os.path.join(o.out, 'materials/00_d3r_marsrock.mtr'), 'w', newline='\n').write('\n'.join(lines))
    # holes: from the walkable places, everything the old canyon hid must still be hidden
    r = np.random.default_rng(5); w = r.dirichlet([1, 1, 1], 60); pts = (np.einsum('kc,ncj->nkj', w, P0[F0])).reshape(-1, 3); near = np.minimum(cKDTree(X[np.unique(fr)]).query(pts)[0], cKDTree(Y[np.unique(F[issand])]).query(pts)[0]); print('farthest an old point is from the new surface: %.0f units' % near.max())
if __name__ == '__main__': main()
