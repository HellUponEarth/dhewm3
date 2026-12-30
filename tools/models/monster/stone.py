#!/usr/bin/env python3
# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rounder caves, boulders and pillars for Doom 3, made from the player's own copy of the game.

python stone.py --game "D:/GOGGames/DOOM 3" --out zz_d3r_stone.pk4 [--only cav_egg] [--beside D3R] [--list]

These models wear the repeating pictures of the walls around them, and the engine already gives those real depth. What they
lack is shape: a pillar has twelve sides and a boulder thirty. So only the shape changes here. Smooth sides get round, sharp
edges stay, and rough rock breaks into chips. Materials and the texture layout stay, so the pack holds nothing but models.
Edges that touch the level don't move, and the player walks on the original triangles.

The output is derived from id Software's data: it is for the player's own use, never for the repository. Needs numpy and scipy.
"""
import argparse, glob, os, re, sys, time, zipfile
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from scipy.spatial import cKDTree
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]
import ase, lwo, ma, relief
from rebuild import Game, blocks, norm, strip

ROCK = re.compile(r'^textures/(rock/|pat/meteor|erebus/ereb_caverock|david/(?!emit|cavsolar)\w*(sharprock|lavascroll|rock)|hell/(sharprock|rock|hhrubble|greenrocks|lava1sharprock|lava\w*rock|dirt02|cracked|bloodsharprock)|caves/rubble)|^models/mapobjects/steve_temp/tooth2sharprock')   # breaks into chips
CARVED = re.compile(r'^textures/(caves/(?!metalswatch|cavf|cavwaf)|hell/(?!clouds|emit|lava1move|hellanustube|lavasharpy|wood))')   # cut stone, bark and flesh: round where it is smooth, no chips
SOLID = 'd3r_models/stone_collision'   # invisible, and sounds like stone under the player's feet

def load(data, name):
    """points, and per corner: triangle's points, texture position, colour (or None); per triangle: material. Triangles are counter-clockwise from outside"""
    if name.endswith('.lwo'):
        P, F = lwo.read(data); col = lwo.colours(data); T, UV, C, M = [], [], [], []
        for n, (v, m, uv) in enumerate(F):
            for k in range(1, len(v)-1):
                c = (0, k+1, k); T.append([v[i] for i in c]); UV.append([uv[i] for i in c]); M.append(m); C.append([col(n, v[i], m) for i in c])
        return np.array(P, 'f8'), np.array(T), np.array(UV, 'f8'), np.array(C, 'f8'), M
    if name.endswith('.ma'):
        P, T, UV, C, M = [], [], [], [], []; at = 0
        for m, p, t, uv, c, _ in ma.read(data): P.append(p); T.append(t[:, ::-1]+at); at += len(p); UV.append(uv[:, ::-1]); C.append(c[:, ::-1]); M += [re.sub(r'^.*?(?=(models|textures)/)', '', norm(m or '_default'))]*len(t)
        return np.concatenate(P), np.concatenate(T), np.concatenate(UV), np.concatenate(C), M
    t = data.decode('latin-1'); num = lambda tag, g, n: np.array([x.split()[1:n+1] for x in re.findall(r'\*'+tag+r'[ \t]+([^\n\r]+)', g)], 'f8').reshape(-1, n); P, T, UV, C, M = [], [], [], [], []; at = 0
    mats = [(re.search(r'\*BITMAP\s+"([^"]*)"', b) or re.search(r'"([^"]*)"', b))[1] for b in re.split(r'\*MATERIAL \d+', t.split('*GEOMOBJECT')[0])[1:]]
    mats = [re.sub(r'^.*?(?=(models|textures)/)', '', norm(re.sub(r'\\+', '/', x))) for x in mats]
    for g in t.split('*GEOMOBJECT')[1:]:
        p = num('MESH_VERTEX', g, 3); f = np.array(re.findall(r'\*MESH_FACE\s+\d+:\s+A:\s*(\d+)\s+B:\s*(\d+)\s+C:\s*(\d+)', g), 'i8').reshape(-1, 3); r = re.search(r'\*MATERIAL_REF\s+(\d+)', g)
        tv, tf, cv, cf = num('MESH_TVERT', g, 2), num('MESH_TFACE', g, 3).astype(int), num('MESH_VERTCOL', g, 3), num('MESH_CFACE', g, 3).astype(int)
        P.append(p); T.append(f+at); at += len(p); UV.append(tv[tf] if len(tf) else np.zeros((len(f), 3, 2))); M += [mats[int(r[1])] if r else 'none']*len(f)
        C.append(np.concatenate([cv[cf], np.ones((len(f), 3, 1))], 2) if len(cf) == len(f) and len(cv) else np.ones((len(f), 3, 4)))
    return np.concatenate(P), np.concatenate(T), np.concatenate(UV), np.concatenate(C), M

def value_noise(X, size, seed):
    """smooth random numbers in -1..1 that depend on the place alone, so neighbours always agree"""
    q = X/size; i = np.floor(q).astype(np.int64); f = q-i; f = f*f*(3-2*f); out = np.zeros(len(X))
    for c in range(8):
        o = np.array([c & 1, c >> 1 & 1, c >> 2]); j = (i+o).astype(np.uint64); h = (j[:, 0]*np.uint64(73856093)) ^ (j[:, 1]*np.uint64(19349663)) ^ (j[:, 2]*np.uint64(83492791)) ^ np.uint64(seed*2654435761)
        h = (h ^ h >> np.uint64(13))*np.uint64(0x9E3779B97F4A7C15); h ^= h >> np.uint64(29); out += np.where(o, f, 1-f).prod(1)*((h >> np.uint64(11)).astype('f8')/2**52-1)
    return out

def chips(X, size, seed):
    """broken rock: every cell is a flat facet with its own tilt, and the lower of the neighbouring facets wins"""
    lo = np.floor(X.min(0)/size)-2; n = (np.floor(X.max(0)/size)-lo+3).astype(int); near = np.unique((np.floor(X/size)-lo).astype(int), axis=0)
    g = np.unique((near[:, None]+np.stack(np.meshgrid(*[[-1, 0, 1]]*3), -1).reshape(-1, 3)).reshape(-1, 3), axis=0)+lo; r = np.stack([value_noise(g*17.31+k*5.7+.37, 1., seed+k) for k in range(7)], 1)
    c = (g+.5+.42*r[:, :3])*size; tilt = r[:, 3:6]*.45; base = r[:, 6]*.12*size; d, k = cKDTree(c).query(X, k=5); h = np.einsum('ijk,ijk->ij', tilt[k], X[:, None]-c[k])+base[k]+np.maximum(d-d[:, :1], 0)*.9
    return h.min(1)/size   # further facets count less, so a step never comes from a neighbour that just left the list

def halve(P, A, T, longest, most=400000):
    """halves edges until none is longer. It looks at an edge's length alone, so the parts of a model stay closed"""
    while len(T) < most:
        e = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1); u, inv = np.unique(e, axis=0, return_inverse=True); long = np.round(np.linalg.norm(P[u[:, 0]]-P[u[:, 1]], axis=1), 3) > longest
        if not long.any(): break
        mid = np.full(len(u), -1); mid[long] = len(P)+np.arange(long.sum()); a, b = u[long].T; m = mid[inv.ravel()].reshape(3, -1).T; P = np.concatenate([P, (P[a]+P[b])/2]); A = np.concatenate([A, (A[a]+A[b])/2]); cut = m >= 0; n = cut.sum(1); out = [T[n == 0]]
        t, q = T[n == 3], m[n == 3]; out += [np.stack(x, 1) for x in ((t[:, 0], q[:, 0], q[:, 2]), (q[:, 0], t[:, 1], q[:, 1]), (q[:, 2], q[:, 1], t[:, 2]), (q[:, 0], q[:, 1], q[:, 2]))]
        for r in range(3):
            o = [(r+i) % 3 for i in range(3)]; s = (n == 1) & cut[:, r]; t, q = T[s][:, o], m[s][:, o]; out += [np.stack(x, 1) for x in ((t[:, 0], q[:, 0], t[:, 2]), (q[:, 0], t[:, 1], t[:, 2]))]
            s = (n == 2) & ~cut[:, o[2]]; t, q = T[s][:, o], m[s][:, o]; out += [np.stack(x, 1) for x in ((q[:, 0], t[:, 1], q[:, 1]), (t[:, 0], q[:, 0], q[:, 1]), (t[:, 0], q[:, 1], t[:, 2]))]
        T = np.concatenate(out)
    return P, A, T

def smooth_normals(T, f, area, inv, hard, k):
    """per corner: number of its patch and the patch's normal there. A patch is what hangs together around a point without crossing a sharp edge"""
    n = len(T); up = np.arange(3*n); o = np.argsort(inv, kind='stable'); q = inv[o]; two = np.flatnonzero((q[1:] == q[:-1]) & ~hard[q[1:]]); a, b = o[two], o[two+1]; pairs = []
    for i in (0, 1):   # edge j of a triangle runs from its corner j to corner j+1
        ca = a//3*3+(a % 3+i) % 3
        for h in (0, 1): cb = b//3*3+(b % 3+h) % 3; same = T.ravel()[ca] == T.ravel()[cb]; pairs.append(np.stack([ca[same], cb[same]], 1))
    pairs = np.concatenate(pairs); from scipy.sparse import coo_matrix; from scipy.sparse.csgraph import connected_components
    g = connected_components(coo_matrix((np.ones(len(pairs)), pairs.T), (3*n, 3*n)), directed=False)[1]; N = np.zeros((g.max()+1, 3)); np.add.at(N, g, np.repeat(f*area[:, None], 3, 0)); return g.reshape(-1, 3), relief.unit(N)[g].reshape(-1, 3, 3)

def shape(P, T, UV, C, rock, sharp=48., detail=1., most=24000, beside=None):
    """one closed surface of rock and carved stone; returns points, normals, uv, colours, triangles and the old triangle of each"""
    at = relief.weld(P)[1]; X = P[T].reshape(-1, 3); same = at[T].ravel(); I = np.arange(len(X)).reshape(-1, 3); g = np.cross(X[1::3]-X[0::3], X[2::3]-X[0::3]); size = np.linalg.norm(g, axis=1); f = relief.unit(g); area = size.sum()/2; k = at.max()+1
    N = np.zeros((k, 3)); np.add.at(N, same, np.repeat(g, 3, 0)); N = relief.unit(N)
    # what an edge is: open or shared by three (the level or another part goes on there), sharp, or smooth
    e = np.sort(np.stack([same[I], same[np.roll(I, -1, 1)]], 2).reshape(-1, 2), axis=1); owner = np.repeat(np.arange(len(T)), 3); u, inv, count = np.unique(e, axis=0, return_inverse=True, return_counts=True); inv = inv.ravel(); o = np.argsort(inv, kind='stable'); first = np.cumsum(count)-count; pair = count == 2
    a, b = owner[o[first[pair]]], owner[o[first[pair]+1]]; bend = np.einsum('ij,ij->i', f[a], f[b]); both = rock[a] & rock[b]; free, soft = np.ones(k), np.ones(k); free[np.unique(u[~pair])] = 0; hard = np.where(both, bend < np.cos(np.radians(80)), bend < np.cos(np.radians(sharp))); soft[np.unique(u[pair][hard])] = 0
    rough = np.ones(k); rough[same.reshape(-1, 3)[~rock].ravel()] = 0
    longest = max(3.2, 2.9*np.sqrt(area/(detail*np.clip(area/30, 3000, most)))); own = np.concatenate([np.tile(np.eye(3), (len(T), 1)), np.repeat(np.arange(len(T)), 3)[:, None], UV.reshape(-1, 2), C.reshape(-1, C.shape[-1])], 1)
    # a round rim: along a sharp edge both patches bend the line, each along its own normal. An open edge may swell outwards, over what it stands on, but never away from it and leave a gap
    crease = np.zeros(len(u), bool); crease[pair] = hard; group, G = smooth_normals(same.reshape(-1, 3), f, size, inv, crease | ~pair, k); mate = np.full(len(inv), -1); mate[o[first[pair]]] = o[first[pair]+1]; mate[o[first[pair]+1]] = o[first[pair]]
    corner = same.reshape(-1, 3); lone = u[count == 1]; seat = np.zeros((k, 3)); seat[same] = X; held = np.zeros(k, bool); held[np.unique(u[count > 2])] = True
    if len(lone):
        a, b = seat[lone[:, 0]], seat[lone[:, 1]]; l = np.linalg.norm(b-a, axis=1); near = np.zeros(len(lone), bool); ends = seat[np.unique(lone)]
        for i in range(0, len(lone), 256):   # a part with other corners goes on there
            d = b[i:i+256]-a[i:i+256]; t = np.einsum('ijk,ik->ij', ends[None]-a[i:i+256, None], d)/np.maximum(l[i:i+256, None], 1e-9)**2; far = np.linalg.norm(ends[None]-a[i:i+256, None]-t[..., None]*d[:, None], axis=2); near[i:i+256] = ((t > .02) & (t < .98) & (far < .3)).any(1)
        if beside is not None and len(beside): t = cKDTree(beside); near |= (t.query(a)[0] < .05) & (t.query(b)[0] < .05)   # another material goes on there
        held[np.unique(lone[near])] = True
    free = np.where(held, 0., free); bold = np.where(held, 0., 1.)
    def swell(X0, B, Q, M, c, r):
        flat = np.einsum('ijk,ijk->ij', Q-X0[:, None], M); D = np.einsum('ij,ijk->ik', B*flat, M)*.75; n = np.einsum('ij,ijk->ik', B, M)
        return D*np.where(np.einsum('ij,ij->i', D, n) >= 0, np.where(r, np.einsum('ij,ij->i', B, free[c]), np.einsum('ij,ij->i', B, bold[c])), np.einsum('ij,ij->i', B, free[c]))[:, None]
    X0, A, F = halve(X, own, I, longest); B, t = A[:, :3], np.round(A[:, 3]).astype(int); c = corner[t]; Q, M = X[I[t]], G[t]; move = swell(X0, B, Q, M, c, rock[t])
    for j in range(3):   # points on edge j also follow the patch on its other side
        s = np.flatnonzero((B[:, (j+2) % 3] < 1e-9) & (mate[t*3+j] >= 0) & crease[inv[t*3+j]])
        if not len(s): continue
        q = mate[t[s]*3+j]; h, e0 = q//3, q % 3; b = np.zeros((len(s), 3)); at0 = np.arange(len(s))
        for i in (0, 1): w = B[s, (j+i) % 3]; v = c[s, (j+i) % 3]; p = np.where(corner[h, e0] == v, e0, (e0+1) % 3); b[at0, p] = w
        apart = np.stack([(group[h, i][:, None] != group[t[s]]).all(1) for i in range(3)], 1); m = G[h]*apart[..., None]; move[s] += swell(X0[s], b, X[I[h]], m, corner[h], rock[h])
    way = relief.unit(np.einsum('ij,ijk->ik', B, N[c])); far = np.linalg.norm(move, axis=1); Y = X0+move*np.minimum(1, np.where(np.abs(move[:, 2]) > .7*far, 2., 8.)/np.maximum(far, 1e-9))[:, None]   # a landscape has triangles of a thousand units: their middle must not swell into the rooms
    w = np.einsum('ij,ij->i', B, (free*rough)[c])
    if w.any():
        r = w > 0; big = np.ptp(P, 0).max(); h = np.zeros(len(X0))
        for i, (s, high) in enumerate(((56, 7), (22, 3.2), (9, 1.3))):   # chips smaller than two triangles would only be jagged
            if s < 2*longest*.7: continue
            h[r] += high*min(1, big/(s*2.2))**2*chips(X0[r]+(2*s*.1*np.stack([value_noise(X0[r], s, 91+j) for j in range(3)], 1)), s, 7+i)*2
        h *= np.where(way[:, 2] > .7, .4, 1)   # the player walks on the original triangles
        Y = Y+way*(np.clip(h, -6, 6)*np.minimum(w*1.5, 1))[:, None]
    # shading follows the new shape, but not around a sharp edge
    g = np.cross(Y[F[:, 1]]-Y[F[:, 0]], Y[F[:, 2]]-Y[F[:, 0]]); fn = relief.unit(g); spot = relief.weld(X0)[1][F].ravel(); corner = np.argsort(spot, kind='stable'); n = np.cumsum(np.bincount(spot)); start = np.concatenate([[0], n[:-1]]); face = np.repeat(np.arange(len(F)), 3); out = np.zeros((len(spot), 3)); most = np.bincount(spot).max(); lim = np.where(rock[t[F[:, 0]]], np.cos(np.radians(75)), np.cos(np.radians(sharp)))
    for j in range(most):
        i = start[spot]+j; ok = i < n[spot]; q = face[corner[np.minimum(i, len(corner)-1)]]; ok &= np.einsum('ij,ij->i', fn[face], fn[q]) > lim[face]; out += np.where(ok[:, None], g[q], 0)
    A = A[F.ravel()]; return Y[F.ravel()], relief.unit(out), A[:, 4:6], A[:, 6:], np.arange(len(spot)).reshape(-1, 3), t[F[:, 0]], (len(T), len(F), longest, np.linalg.norm(Y-X0, axis=1).max())

def job(a):
    name, data, air, path, detail, most = a; P, T, UV, C, M = load(data, name); key = [norm(m).removesuffix('.tga') for m in M]; rock = np.array([bool(ROCK.search(k)) for k in key]); mine = rock | np.array([bool(CARVED.search(k)) for k in key]); out = []; M = np.array(M, object); note = ''
    ok = np.linalg.norm(np.cross(P[T[:, 1]]-P[T[:, 0]], P[T[:, 2]]-P[T[:, 0]]), axis=1) > 1e-6; mine &= ok
    if mine.any():
        X, N, U, K, F, t, s = shape(P, T[mine], UV[mine], C[mine], rock[mine], detail=detail, most=most, beside=P[np.unique(T[~mine & ok])]); note = '%d -> %d triangles, edges %.1f, moved up to %.1f' % s
        if s[3] < .02: return name, 'flat all over, left as it is'
        whose = M[mine][t]
        for m in dict.fromkeys(whose):
            c = F[whose == m].ravel(); q = np.round(np.concatenate([X[c], N[c], U[c], K[c]], 1), 4); _, first, inv = np.unique(q, axis=0, return_index=True, return_inverse=True); c = c[first]; out.append((m, X[c], N[c], U[c], inv.reshape(-1, 3), K[c]))
    for m in dict.fromkeys(M[~mine & ok]):
        q = T[(M == m) & ~mine & ok]; s = (M == m) & ~mine & ok; X = P[q].reshape(-1, 3); g = np.cross(X[1::3]-X[0::3], X[2::3]-X[0::3]); at = relief.weld(X)[1]; n = np.zeros((at.max()+1, 3)); np.add.at(n, at, np.repeat(g, 3, 0)); n = relief.unit(n)[at]; own = np.repeat(relief.unit(g), 3, 0); n = np.where((np.einsum('ij,ij->i', n, own) > .7)[:, None], n, own); out.append((m, X, n, UV[s].reshape(-1, 2), np.arange(len(X)).reshape(-1, 3), C[s].reshape(-1, C.shape[-1])))
    if 'textures/common/collision' not in key:
        s = np.array([k not in air for k in key]) & ok
        if s.any(): ids, inv = np.unique(T[s], return_inverse=True); out.append((SOLID, P[ids], np.tile([0., 0, 1], (len(ids), 1)), np.zeros((len(ids), 2)), inv.reshape(-1, 3), np.ones((len(ids), 4))))
    os.makedirs(os.path.dirname(path), exist_ok=True); (lwo if name.endswith('.lwo') else ma if name.endswith('.ma') else ase).write(path, [o[:5] for o in out], colours=None if all((o[5] == 1).all() for o in out) else [o[5] for o in out]); return name, note

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument('--game', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', action='append', default=[]); ap.add_argument('--beside', metavar='FOLDER', help='installed packs: what they have stays as it is'); ap.add_argument('--over', action='append', default=[], metavar='NAME', help='installed packs with this in their name may be replaced'); ap.add_argument('--addon', action='store_true', help='the models that only Resurrection of Evil has'); ap.add_argument('--jobs', type=int, default=4); ap.add_argument('--detail', type=float, default=1., help='scales the triangle counts'); ap.add_argument('--most', type=int, default=24000, help='triangles of the largest models'); ap.add_argument('--share', type=float, default=.5, help='how much of a model must be stone'); ap.add_argument('--list', action='store_true'); a = ap.parse_args()
    G = Game(a.game, a.addon); stock = {}; have = set(); todo = []
    for n in G.list('.mtr'):
        for k, b in blocks(strip(G.text(n))): stock[norm(k)] = b if a.addon and n in G.new else stock.get(norm(k), b)
    for p in glob.glob(os.path.join(a.beside, '*.pk4')) if a.beside else []:
        if not any(o in os.path.basename(p) for o in a.over): have |= {n.lower() for n in zipfile.ZipFile(p).namelist()}
    air = {k for k, b in stock.items() if re.search(r'(?i)\bnonsolid\b', b)}; work = a.out+'_files'
    for n in G.list('.lwo')+G.list('.ase')+G.list('.ma'):
        if n in have or a.addon and n not in G.new or a.only and not any(o in n for o in a.only) or not re.match('models/(mapobjects|mal|outdoors%s)/' % ('|david|patj|ctf|ted' if a.addon else ''), n): continue
        data = G.read(n)
        try: P, T, UV, C, M = load(data, n)
        except Exception as e: print('unreadable', n, repr(e)); continue
        stone = sum(bool(ROCK.search(k) or CARVED.search(k)) for k in (norm(m).removesuffix('.tga') for m in M))
        if len(T) and stone >= a.share*sum('common/collision' not in m.lower() for m in M) and stone: todo.append((n, data, air, os.path.join(work, *n.split('/')), a.detail, a.most))
    print(len(todo), 'models', flush=True)
    if a.list: print('\n'.join(t[0] for t in todo)); return
    t0 = time.time()
    with ProcessPoolExecutor(a.jobs) as ex:
        for i, (n, note) in enumerate(ex.map(job, sorted(todo, key=lambda x: -len(x[1])))): print('%d/%d %s: %s' % (i+1, len(todo), n, note), flush=True)
    os.makedirs(work+'/materials', exist_ok=True); open(work+'/materials/00_d3r_stone.mtr', 'w', newline='\n').write('// What the player walks on and shoots at in the models of tools/models/monster/stone.py\n\n%s\n{\n\tstone\n\tnoshadows\n\tcollision\n}\n' % SOLID)
    with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for d, _, names in os.walk(work):
            for x in sorted(names): p = os.path.join(d, x); z.write(p, os.path.relpath(p, work).replace(os.sep, '/'))
    print('wrote %s, %.0f MB, %.0f s' % (a.out, os.path.getsize(a.out)/2**20, time.time()-t0))

if __name__ == '__main__': main()
